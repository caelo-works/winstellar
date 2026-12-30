// Runs the installed-form thumbnailer the way a file manager does and checks
// the PNG it leaves behind.

#include "helpers/synth_fits.h"
#include "helpers/synth_xisf.h"
#include "helpers/test_env.h"

#include <gtest/gtest.h>

#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

class Thumbnailer : public ::testing::Test {
protected:
    void SetUp() override {
        dir_ = fs::temp_directory_path() /
               ("nuxstellar_thumb_" + std::to_string(wst::process_id()));
        fs::create_directories(dir_);
    }
    void TearDown() override {
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }

    // Exit code of the thumbnailer, or -1 if it crashed or could not start.
    static int run(std::vector<std::string> args) {
        args.insert(args.begin(), NUXSTELLAR_THUMBNAILER_PATH);
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(a.data());
        argv.push_back(nullptr);
        const pid_t pid = ::fork();
        if (pid == 0) {
            ::execv(argv[0], argv.data());
            ::_exit(127);
        }
        int status = 0;
        if (pid < 0 || ::waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) return -1;
        return WEXITSTATUS(status);
    }

    // Width and height from the PNG header; {0, 0} when it is not a PNG.
    static std::array<uint32_t, 2> png_size(const fs::path& p) {
        std::array<unsigned char, 24> h{};
        std::ifstream in(p, std::ios::binary);
        if (!in.read(reinterpret_cast<char*>(h.data()), h.size())) return {0, 0};
        if (std::string(h.begin() + 1, h.begin() + 4) != "PNG") return {0, 0};
        auto be = [&](size_t i) {
            return uint32_t{h[i]} << 24 | uint32_t{h[i + 1]} << 16 | uint32_t{h[i + 2]} << 8 | h[i + 3];
        };
        return {be(16), be(20)};
    }

    fs::path dir_;
};

}  // namespace

TEST_F(Thumbnailer, FitsKeepsItsProportions) {
    // Spaces, accents and brackets: file managers pass names verbatim.
    const fs::path in = dir_ / "M31 (2) [Ha] \u00e9t\u00e9.fits", out = dir_ / "out.png";
    ASSERT_FALSE(wst::write_synth_fits((dir_ / "plain.fits").string(),
                                       wst::make_star_field(400, 200)).empty());
    fs::rename(dir_ / "plain.fits", in);
    ASSERT_EQ(run({"-s", "128", in.string(), out.string()}), 0);
    EXPECT_EQ(png_size(out), (std::array<uint32_t, 2>{128, 64}));
}

TEST_F(Thumbnailer, SmallImagesAreNotEnlarged) {
    const fs::path in = dir_ / "small.fits", out = dir_ / "out.png";
    ASSERT_FALSE(wst::write_synth_fits(in.string(), wst::make_star_field(64, 48)).empty());
    ASSERT_EQ(run({"-s", "256", in.string(), out.string()}), 0);
    EXPECT_EQ(png_size(out), (std::array<uint32_t, 2>{64, 48}));
}

TEST_F(Thumbnailer, XisfWorksToo) {
    const fs::path in = dir_ / "a.xisf", out = dir_ / "out.png";
    std::vector<float> px(60 * 40);
    for (size_t i = 0; i < px.size(); ++i) px[i] = static_cast<float>(i % 97) / 97.0f;
    const auto bytes = wst::make_synth_xisf(60, 40, px);
    std::ofstream(in, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    ASSERT_EQ(run({in.string(), out.string()}), 0);
    EXPECT_EQ(png_size(out), (std::array<uint32_t, 2>{60, 40}));
}

TEST_F(Thumbnailer, BadInputFailsWithoutLeavingAFile) {
    const fs::path in = dir_ / "bad.fits", out = dir_ / "out.png";
    std::ofstream(in) << "not a FITS file";
    EXPECT_EQ(run({in.string(), out.string()}), 1);
    EXPECT_EQ(run({(dir_ / "missing.fits").string(), out.string()}), 1);
    EXPECT_FALSE(fs::exists(out));
    EXPECT_EQ(run({"-s", "0", in.string(), out.string()}), 2);
    EXPECT_EQ(run({in.string()}), 2);
}
