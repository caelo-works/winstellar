// load_preview against the full decoder: a sparse read must give the same
// picture, the same way up and in the same colours.

#include "fits_core/fits_loader.h"
#include "fits_core/fits_render.h"
#include "fits_core/fits_stretch.h"
#include "fits_core/preview.h"
#include "helpers/synth_fits.h"
#include "helpers/synth_xisf.h"
#include "helpers/test_env.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr int kSide = 256;

class PreviewTest : public ::testing::Test {
protected:
    void SetUp() override {
        dir_ = fs::temp_directory_path() / ("winstellar_preview_" + std::to_string(wst::process_id()));
        fs::create_directories(dir_);
    }
    void TearDown() override {
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }

    static fitsx::RenderedBitmap render(const fitsx::Preview& p) {
        return fitsx::render_to_bgra(p.image, p.stretch, kSide, kSide);
    }

    // Largest difference between the two pictures, averaged over 16x16 tiles so
    // that noise does not count, per channel, in 8-bit levels. Tiles touching a
    // saturated blob are left out: which rows are sampled moves its hard edge by a
    // fraction of a pixel, worth several levels there and nothing elsewhere.
    static int worst_tile_difference(const fs::path& path) {
        const auto full = fitsx::load_from_file(path, true);
        const auto preview = fitsx::load_preview(path, kSide);
        if (!full.success || !preview.success) return 255;
        // Prove the sparse path ran at all.
        EXPECT_LT(preview.image.width, full.image.width);
        EXPECT_EQ(preview.image.is_rgb(), full.image.is_rgb());

        const auto a = fitsx::render_to_bgra(full.image, fitsx::compute_auto_stretch(full.image),
                                             kSide, kSide);
        const auto b = render(preview);
        EXPECT_EQ(a.width, b.width);
        EXPECT_EQ(a.height, b.height);
        if (a.width != b.width || a.height != b.height) return 255;
        int worst = 0, compared = 0, skipped = 0;
        for (int ty = 0; ty + 16 <= a.height; ty += 16)
            for (int tx = 0; tx + 16 <= a.width; tx += 16)
                for (int c = 0; c < 3; ++c) {
                    int sa = 0, sb = 0;
                    bool blob = false;
                    for (int y = ty; y < ty + 16; ++y)
                        for (int x = tx; x < tx + 16; ++x) {
                            const size_t i = static_cast<size_t>(y) * a.stride_bytes + x * 4 + c;
                            sa += a.bgra[i];
                            sb += b.bgra[i];
                            blob = blob || a.bgra[i] > 200 || b.bgra[i] > 200;
                        }
                    if (blob) { ++skipped; continue; }
                    ++compared;
                    worst = std::max(worst, std::abs(sa - sb) / 256);
                }
        EXPECT_GT(compared, 5 * skipped);
        return worst;
    }

    fs::path dir_;
};

// Noisy sky brightening towards one corner, so nothing about it is symmetric,
// plus a few saturated blobs: like stars, they set the range of a real frame.
float sky(int x, int y, int w, int h) {
    for (const auto& [bx, by] : std::array<std::pair<int, int>, 3>{
             {{w / 5, h / 3}, {w / 2, h / 6}, {w * 3 / 4, h * 4 / 5}}})
        if (std::abs(x - bx) < w / 100 && std::abs(y - by) < w / 100) return 32000.0f;
    return 1000.0f + 150.0f * static_cast<float>(x) / w + 250.0f * static_cast<float>(y) / h;
}

}  // namespace

TEST_F(PreviewTest, MonoFitsMatchesTheFullDecode) {
    const int w = 6000, h = 4000;
    std::mt19937 rng(1);
    std::normal_distribution<float> noise(0.0f, 60.0f);
    std::vector<uint16_t> px(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            px[static_cast<size_t>(y) * w + x] = static_cast<uint16_t>(sky(x, y, w, h) + noise(rng));
    const fs::path p = dir_ / "mono.fits";
    ASSERT_FALSE(wst::write_synth_fits_u16(p.string(), w, h, px, {}, {}).empty());
    EXPECT_LE(worst_tile_difference(p), 3);
}

TEST_F(PreviewTest, BayerFitsKeepsItsColours) {
    const int w = 6000, h = 4000;
    std::mt19937 rng(2);
    std::normal_distribution<float> noise(0.0f, 60.0f);
    std::vector<uint16_t> px(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            // RGGB, with red growing to the right and blue shrinking.
            const float t = static_cast<float>(x) / w;
            const bool red = !(x & 1) && !(y & 1), blue = (x & 1) && (y & 1);
            const float gain = red ? 0.7f + t : blue ? 1.7f - t : 1.2f;
            px[static_cast<size_t>(y) * w + x] =
                static_cast<uint16_t>(gain * sky(x, y, w, h) + noise(rng));
        }
    const fs::path p = dir_ / "osc.fits";
    ASSERT_FALSE(wst::write_synth_fits_u16(p.string(), w, h, px, {{"BAYERPAT", "RGGB"}}, {}).empty());
    EXPECT_LE(worst_tile_difference(p), 4);
}

TEST_F(PreviewTest, RgbXisfMatchesTheFullDecode) {
    const int w = 2400, h = 1600;
    std::mt19937 rng(3);
    std::normal_distribution<float> noise(0.0f, 0.001f);
    std::array<std::vector<float>, 3> c;
    for (int k = 0; k < 3; ++k) {
        c[k].resize(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                c[k][static_cast<size_t>(y) * w + x] =
                    sky(x, y, w, h) / 65535.0f * (1.0f + 0.3f * k) + noise(rng);
    }
    const auto bytes = wst::make_synth_xisf_rgb(w, h, c[0], c[1], c[2]);
    const fs::path p = dir_ / "rgb.xisf";
    std::ofstream(p, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    EXPECT_LE(worst_tile_difference(p), 3);
}

TEST_F(PreviewTest, SmallImageInALargeXisfIsReadSparsely) {
    // Integrated masters carry rejection and weight maps after the image.
    const int w = 1200, h = 800;
    std::vector<float> px(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            px[static_cast<size_t>(y) * w + x] = sky(x, y, w, h) / 65535.0f + 1e-4f * ((x * 7 + y * 13) % 11);
    const auto bytes = wst::make_synth_xisf(w, h, px);
    const fs::path p = dir_ / "maps.xisf";
    std::ofstream(p, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    fs::resize_file(p, 60u << 20);
    EXPECT_LE(worst_tile_difference(p), 3);
}

TEST_F(PreviewTest, SmallFilesAreReadInFull) {
    const fs::path p = dir_ / "small.fits";
    ASSERT_FALSE(wst::write_synth_fits(p.string(), wst::make_star_field(800, 600)).empty());
    const auto r = fitsx::load_preview(p, kSide);
    ASSERT_TRUE(r.success) << r.error;
    EXPECT_EQ(r.image.width, 800);
    EXPECT_EQ(r.image.height, 600);
}

TEST_F(PreviewTest, TruncatedFilesFailCleanly) {
    const int w = 6000, h = 4000;
    const fs::path p = dir_ / "cut.fits";
    ASSERT_FALSE(wst::write_synth_fits_u16(p.string(), w, h,
        std::vector<uint16_t>(static_cast<size_t>(w) * h, 1000), {}, {}).empty());
    fs::resize_file(p, 40u << 20);
    EXPECT_FALSE(fitsx::load_preview(p, kSide).success);
    EXPECT_FALSE(fitsx::load_preview(dir_ / "missing.fits", kSide).success);
}
