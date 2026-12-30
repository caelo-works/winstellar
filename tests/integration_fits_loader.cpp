#include "fits_core/fits_loader.h"
#include "helpers/synth_fits.h"
#include "helpers/test_env.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

// Per-test temp file in %TEMP%, deleted on TearDown. Avoids ordering issues
// with concurrent tests running from CTest.
class TempFitsFile {
public:
    explicit TempFitsFile(const std::string& tag) {
        path_ = fs::temp_directory_path() /
                ("winstellar_test_" + tag + "_" + std::to_string(wst::process_id()) + ".fits");
        fs::remove(path_);
    }
    ~TempFitsFile() {
        std::error_code ec;
        fs::remove(path_, ec);
    }
    std::string     utf8() const { return path_.string(); }
    const fs::path& path() const { return path_; }
private:
    fs::path path_;
};

}  // namespace

TEST(FitsLoader, TruncatedPixelDataIsAnError) {
    TempFitsFile f("truncated");
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), wst::make_star_field(300, 200)).empty());
    std::ifstream in(f.path(), std::ios::binary);
    const std::vector<char> all((std::istreambuf_iterator<char>(in)), {});
    const auto full = fitsx::load_from_memory(all.data(), all.size());
    ASSERT_TRUE(full.success) << full.error;

    // Interrupted copies: cut mid-data, and just before the last pixels.
    const size_t header = all.size() / 2880 * 2880 - (300u * 200u * 4u + 2879) / 2880 * 2880;
    const size_t end = header + 300u * 200u * 4u;
    for (const size_t keep : {header, header + 5000, end - 1}) {
        const std::vector<char> cut(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(keep));
        EXPECT_FALSE(fitsx::load_from_memory(cut.data(), cut.size()).success) << keep;
    }
    // Only the trailing padding missing: every pixel is there, so it still opens.
    const std::vector<char> unpadded(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(end));
    const auto r = fitsx::load_from_memory(unpadded.data(), unpadded.size());
    ASSERT_TRUE(r.success) << r.error;
    EXPECT_EQ(r.image.data, full.image.data);
}

TEST(FitsLoader, LoadsSyntheticConstantImage) {
    TempFitsFile f("constant");
    auto spec = wst::make_constant(32, 24, 1234.0f);
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());

    auto r = fitsx::load_from_file(f.path());
    ASSERT_TRUE(r.success) << r.error;
    EXPECT_EQ(r.image.width,  32);
    EXPECT_EQ(r.image.height, 24);
    EXPECT_EQ(r.image.data.size(), 32u * 24u);
    // Every pixel should be the constant we wrote.
    for (float v : r.image.data) EXPECT_FLOAT_EQ(v, 1234.0f);
    // BSCALE/BZERO default to 1/0 when not present.
    EXPECT_DOUBLE_EQ(r.image.bzero,  0.0);
    EXPECT_DOUBLE_EQ(r.image.bscale, 1.0);
    // Note: for a constant image vmin == vmax, so the loader applies its
    // [0,1] fallback to source_min/max to avoid downstream zero-division —
    // this is intentional, not a bug.
    EXPECT_DOUBLE_EQ(r.image.source_min, 0.0);
    EXPECT_DOUBLE_EQ(r.image.source_max, 1.0);
}

TEST(FitsLoader, RecordsSourceRangeFromVaryingPixels) {
    TempFitsFile f("ramp");
    wst::SynthFits spec;
    spec.width = 16; spec.height = 16;
    spec.pixels.resize(256);
    for (size_t i = 0; i < spec.pixels.size(); ++i)
        spec.pixels[i] = 100.0f + static_cast<float>(i);   // 100..355
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());

    auto r = fitsx::load_from_file(f.path());
    ASSERT_TRUE(r.success) << r.error;
    EXPECT_DOUBLE_EQ(r.image.source_min, 100.0);
    EXPECT_DOUBLE_EQ(r.image.source_max, 355.0);
}

TEST(FitsLoader, PreservesUserKeywords) {
    TempFitsFile f("keywords");
    auto spec = wst::make_constant(16, 16, 500.0f);
    spec.extra_keywords = {
        {"OBJECT",  "M33"},
        {"FILTER",  "Ha"},
    };
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());

    auto r = fitsx::load_from_file(f.path());
    ASSERT_TRUE(r.success) << r.error;

    auto find = [&](const std::string& key) -> std::string {
        for (const auto& h : r.image.headers) if (h.key == key) return h.value;
        return {};
    };
    EXPECT_EQ(find("OBJECT"), "M33");
    EXPECT_EQ(find("FILTER"), "Ha");
}

TEST(FitsLoader, FlipsRowOrderToTopDown) {
    // Write an image whose first FITS row (bottom of image) is 0 and last
    // row (top of image) is 100. After load we expect row 0 (top of our
    // BGRA-ordered buffer) to hold the 100 value.
    TempFitsFile f("flip");
    wst::SynthFits spec;
    spec.width = 4;
    spec.height = 4;
    spec.pixels.assign(16, 0.0f);
    // Last row in FITS-order (top of image) = 100.
    for (int x = 0; x < 4; ++x) spec.pixels[12 + x] = 100.0f;
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());

    auto r = fitsx::load_from_file(f.path());
    ASSERT_TRUE(r.success) << r.error;
    // Top row in the loaded image (data[0..3]) should now hold 100.
    EXPECT_FLOAT_EQ(r.image.data[0], 100.0f);
    EXPECT_FLOAT_EQ(r.image.data[1], 100.0f);
    EXPECT_FLOAT_EQ(r.image.data[2], 100.0f);
    EXPECT_FLOAT_EQ(r.image.data[3], 100.0f);
    EXPECT_FLOAT_EQ(r.image.data[12], 0.0f);   // bottom row = 0
}

TEST(FitsLoader, MonoFrameStaysMono) {
    // A plain 2-D frame with no BAYERPAT must not be treated as color.
    TempFitsFile f("mono");
    auto spec = wst::make_constant(16, 16, 800.0f);
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());
    auto r = fitsx::load_from_file(f.path());
    ASSERT_TRUE(r.success) << r.error;
    EXPECT_FALSE(r.image.is_rgb());
    EXPECT_TRUE(r.image.data_g.empty());
}

TEST(FitsLoader, DebayersRggbAndKeepsRedInRedChannel) {
    // Neutral background (all sites = 1000 -> R=G=B after demosaic, so
    // gray-world is a near no-op) with a central red blob: only the Red
    // photosites are boosted. After debayer the blob must dominate the RED
    // channel -- if the row-flip swapped the Bayer parity, it would land in
    // Blue instead, which this test rejects.
    const int w = 32, h = 32;
    auto color_rggb = [](int x, int y) {
        static const int t[2][2] = { {0, 1}, {1, 2} };
        return t[y & 1][x & 1];
    };
    wst::SynthFits spec;
    spec.width = w; spec.height = h;
    spec.pixels.assign(static_cast<size_t>(w) * h, 1000.0f);
    for (int y = 12; y < 20; ++y)
        for (int x = 12; x < 20; ++x)
            if (color_rggb(x, y) == 0)   // Red photosites in the blob
                spec.pixels[static_cast<size_t>(y) * w + x] = 5000.0f;
    spec.extra_keywords = { {"BAYERPAT", "RGGB"} };

    TempFitsFile f("bayer");
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());
    auto r = fitsx::load_from_file(f.path());
    ASSERT_TRUE(r.success) << r.error;
    ASSERT_TRUE(r.image.is_rgb());
    EXPECT_EQ(r.image.data.size(),   static_cast<size_t>(w) * h);
    EXPECT_EQ(r.image.data_g.size(), static_cast<size_t>(w) * h);
    EXPECT_EQ(r.image.data_b.size(), static_cast<size_t>(w) * h);

    // Brightest Red pixel is the blob; it must out-shine its own G/B there.
    size_t mi = 0;
    for (size_t i = 1; i < r.image.data.size(); ++i)
        if (r.image.data[i] > r.image.data[mi]) mi = i;
    EXPECT_GT(r.image.data[mi], 3000.0f);
    EXPECT_GT(r.image.data[mi], r.image.data_g[mi] * 1.8f);
    EXPECT_GT(r.image.data[mi], r.image.data_b[mi] * 1.8f);

    // The blue channel never received the blob (no R/B swap).
    float maxb = 0.0f;
    for (float v : r.image.data_b) maxb = std::max(maxb, v);
    EXPECT_LT(maxb, 2500.0f);
}

TEST(FitsLoader, LoadsThreePlaneRgbCube) {
    const int w = 16, h = 16;
    const size_t npix = static_cast<size_t>(w) * h;
    std::vector<float> rr(npix, 1000.0f), gg(npix, 2000.0f), bb(npix, 3000.0f);
    TempFitsFile f("cube");
    ASSERT_FALSE(wst::write_synth_fits_rgb_cube(f.utf8(), w, h, rr, gg, bb).empty());

    auto r = fitsx::load_from_file(f.path());
    ASSERT_TRUE(r.success) << r.error;
    ASSERT_TRUE(r.image.is_rgb());
    EXPECT_EQ(r.image.width, w);
    EXPECT_EQ(r.image.height, h);
    // Cube path applies no white balance: constants survive verbatim.
    EXPECT_FLOAT_EQ(r.image.data[0],   1000.0f);
    EXPECT_FLOAT_EQ(r.image.data_g[0], 2000.0f);
    EXPECT_FLOAT_EQ(r.image.data_b[0], 3000.0f);
}

TEST(FitsLoader, ReportsErrorOnMissingFile) {
    auto r = fitsx::load_from_file(fs::temp_directory_path() / "winstellar-no-such-dir" / "nope.fits");
    EXPECT_FALSE(r.success);
    EXPECT_FALSE(r.error.empty());
}

TEST(FitsLoader, ReportsErrorOnNonFitsContent) {
    // Write garbage bytes to a .fits path — load_from_memory should refuse.
    TempFitsFile f("notfits");
    {
        std::ofstream out(f.path(), std::ios::binary);
        ASSERT_TRUE(out.is_open());
        out << "this is definitely not a FITS file";
    }
    auto r = fitsx::load_from_file(f.path());
    EXPECT_FALSE(r.success);
}

namespace {
std::vector<uint8_t> read_all_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)),
                                std::istreambuf_iterator<char>());
}
}  // namespace

// parse_fits_metadata must return dimensions + keywords WITHOUT reading pixels,
// and must keep working on a buffer truncated before the pixel data ends -- the
// property handler caps its buffer at 32 MB, so large frames arrive header-only.
TEST(FitsMetadata, HeaderOnlyParseSurvivesTruncation) {
    TempFitsFile f("meta");
    auto spec = wst::make_constant(40, 30, 7.0f);
    spec.extra_keywords.emplace_back("OBJECT", "'M42'");
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());

    auto bytes = read_all_bytes(f.path());
    ASSERT_GT(bytes.size(), 2880u);

    // Full buffer.
    auto full = fitsx::parse_fits_metadata(bytes.data(), bytes.size());
    ASSERT_TRUE(full.success) << full.error;
    EXPECT_EQ(full.width, 40);
    EXPECT_EQ(full.height, 30);

    // Truncated to the first header block only (drops all pixel data), which is
    // exactly the >32 MB scenario. Metadata must still come through.
    auto trunc = fitsx::parse_fits_metadata(bytes.data(), 2880);
    ASSERT_TRUE(trunc.success) << trunc.error;
    EXPECT_EQ(trunc.width, 40);
    EXPECT_EQ(trunc.height, 30);
    bool found_object = false;
    for (const auto& h : trunc.headers)
        if (h.key == "OBJECT") { found_object = true; break; }
    EXPECT_TRUE(found_object) << "OBJECT keyword missing from header-only parse";
}

// ---------------------------------------------------------------------------
//  Robustness: malformed / truncated / hostile buffers must fail cleanly --
//  return !success, never throw or crash. This is the class of input the
//  in-process Explorer shell handlers face (guarded loaders + #2 try/catch).
// ---------------------------------------------------------------------------

TEST(Robustness, NullAndTinyBuffersFailCleanly) {
    EXPECT_NO_THROW({ auto r = fitsx::load_from_memory(nullptr, 0);
                      EXPECT_FALSE(r.success); });
    const uint8_t one = 0x42;
    EXPECT_NO_THROW({ auto r = fitsx::load_from_memory(&one, 1);
                      EXPECT_FALSE(r.success); });
}

TEST(Robustness, GarbageBufferFailsCleanly) {
    std::vector<uint8_t> g(8000);
    uint32_t s = 0x12345678u;
    for (auto& b : g) { s = s * 1103515245u + 12345u; b = static_cast<uint8_t>(s >> 16); }
    EXPECT_NO_THROW({ auto r = fitsx::load_from_memory(g.data(), g.size());
                      EXPECT_FALSE(r.success); });
}

TEST(Robustness, TruncatedFitsDoesNotThrowOrCrash) {
    // A valid FITS header whose pixel data is cut off at various points. The
    // property we guarantee is *no throw / no crash / no out-of-bounds read* --
    // CFITSIO may be lenient and zero-fill a mildly truncated frame (success) or
    // reject it (error); both are fine as long as it stays contained.
    TempFitsFile f("trunc");
    auto spec = wst::make_constant(64, 64, 1000.0f);
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());
    auto bytes = read_all_bytes(f.path());
    ASSERT_GT(bytes.size(), 2880u);
    for (size_t keep : { size_t(16), size_t(2880), bytes.size() / 2, bytes.size() - 16 }) {
        SCOPED_TRACE("keep=" + std::to_string(keep));
        EXPECT_NO_THROW({
            volatile bool ok = fitsx::load_from_memory(bytes.data(), keep).success;
            (void)ok;
        });
    }
}

TEST(Robustness, CorruptedFitsMagicFailsCleanly) {
    TempFitsFile f("badmagic");
    auto spec = wst::make_constant(32, 32, 100.0f);
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());
    auto bytes = read_all_bytes(f.path());
    ASSERT_GT(bytes.size(), 6u);
    // Clobber the "SIMPLE" card so nothing claims the buffer.
    bytes[0] = 'X'; bytes[1] = 'X'; bytes[2] = 'X';
    EXPECT_NO_THROW({ auto r = fitsx::load_from_memory(bytes.data(), bytes.size());
                      EXPECT_FALSE(r.success); });
}

TEST(FitsLoader, FastColourDecodeMatchesTheFullOneAtHalfSize) {
    // 2050 x 2048 is just large enough for the fast path. The top-left quarter
    // is brighter, so a missed or doubled row flip shows up as well.
    const int W = 2050, H = 2048;
    TempFitsFile f("fastosc");
    wst::SynthFits spec;
    spec.width = W; spec.height = H;
    spec.pixels.resize(static_cast<size_t>(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float colour = (y & 1) ? ((x & 1) ? 300.0f : 500.0f) : ((x & 1) ? 500.0f : 400.0f);
            const bool top_left = y >= H / 2 && x < W / 2;     // FITS rows go up
            spec.pixels[static_cast<size_t>(y) * W + x] = colour * (top_left ? 4.0f : 1.0f);
        }
    spec.extra_keywords = {{"BAYERPAT", "RGGB"}};
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());

    const auto full = fitsx::load_from_file(f.path());
    const auto fast = fitsx::load_from_file(f.path(), /*prefer_fast=*/true);
    ASSERT_TRUE(full.success) << full.error;
    ASSERT_TRUE(fast.success) << fast.error;
    EXPECT_EQ(full.image.width, W);
    ASSERT_EQ(fast.image.width, W / 2);
    ASSERT_EQ(fast.image.height, H / 2);
    ASSERT_EQ(fast.image.data.size(), static_cast<size_t>(W / 2) * (H / 2));
    const std::vector<std::pair<int, int>> spots = {{100, 100}, {900, 100}, {100, 900}, {900, 900}};
    for (const auto& [x, y] : spots) {
        const size_t i = static_cast<size_t>(y) * (W / 2) + x;
        const size_t j = static_cast<size_t>(y) * 2 * W + static_cast<size_t>(x) * 2;
        EXPECT_NEAR(fast.image.data[i],   full.image.data[j],   0.5f) << x << "," << y;
        EXPECT_NEAR(fast.image.data_g[i], full.image.data_g[j], 0.5f) << x << "," << y;
        EXPECT_NEAR(fast.image.data_b[i], full.image.data_b[j], 0.5f) << x << "," << y;
    }
}

TEST(FitsLoader, SmallColourFramesIgnoreTheFastMode) {
    TempFitsFile f("smallosc");
    auto spec = wst::make_constant(64, 48, 500.0f);
    spec.extra_keywords = {{"BAYERPAT", "RGGB"}};
    ASSERT_FALSE(wst::write_synth_fits(f.utf8(), spec).empty());
    const auto r = fitsx::load_from_file(f.path(), /*prefer_fast=*/true);
    ASSERT_TRUE(r.success) << r.error;
    EXPECT_EQ(r.image.width, 64);
    EXPECT_EQ(r.image.height, 48);
}
