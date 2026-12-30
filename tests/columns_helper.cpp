// The program that reads frames for Nautilus, Nemo and Caja, driven the way
// their module drives it, and the text it answers with. File managers sort
// that text byte by byte, so its order has to be the order of the values.

#include "frame_info.h"

#include "helpers/synth_fits.h"
#include "helpers/test_env.h"

#include <gtest/gtest.h>

#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using nux::Field;
using nux::FieldValue;
using nux::sortable_text;

namespace {

// What the user sees: the text without its zero-width sort key.
std::string visible(std::string s) {
    for (const std::string z : {"\u200B", "\u200C", "\u200D", "\u2060"})
        for (size_t at; (at = s.find(z)) != std::string::npos;) s.erase(at, z.size());
    return s;
}

class ColumnsHelper : public ::testing::Test {
protected:
    void SetUp() override {
        ::signal(SIGPIPE, SIG_IGN);   // a dead helper must fail the test, not end it
        dir_ = fs::temp_directory_path() / ("nuxstellar_columns_" + std::to_string(wst::process_id()));
        fs::create_directories(dir_);
        wst::set_env_path("WINSTELLAR_CACHE_DB", dir_ / "cache.db");
    }
    void TearDown() override {
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }

    // One answer per path, split into fields; `status` gets the exit code.
    std::vector<std::vector<std::string>> ask(const std::vector<fs::path>& paths, const char* option = nullptr) {
        int in[2], out[2];
        if (::pipe(in) != 0 || ::pipe(out) != 0) return {};
        const pid_t pid = ::fork();
        if (pid == 0) {
            ::dup2(in[0], 0);
            ::dup2(out[1], 1);
            for (int fd : {in[0], in[1], out[0], out[1]}) ::close(fd);
            ::execl(NUXSTELLAR_COLUMNS_PATH, "nuxstellar-columns", option, nullptr);
            ::_exit(127);
        }
        ::close(in[0]);
        ::close(out[1]);
        std::FILE* answers = ::fdopen(out[0], "r");
        std::vector<std::vector<std::string>> result;
        char* line = nullptr;
        size_t capacity = 0;
        for (const auto& p : paths) {
            const std::string request = p.string();
            if (::write(in[1], request.c_str(), request.size() + 1) < 0) break;
            const ssize_t n = ::getline(&line, &capacity, answers);   // before the next request
            if (n <= 0) break;
            std::vector<std::string> fields;
            std::string field;
            for (const char c : std::string(line, static_cast<size_t>(n) - 1)) {
                if (c == '\t') fields.push_back(std::exchange(field, {}));
                else field += c;
            }
            if (!fields.empty() || !field.empty()) fields.push_back(field);
            result.push_back(std::move(fields));
        }
        std::free(line);
        ::close(in[1]);
        std::fclose(answers);
        ::waitpid(pid, &status_, 0);
        return result;
    }
    static std::string field(const std::vector<std::string>& fields, Field f) {
        const auto i = static_cast<size_t>(f);
        return i < fields.size() ? visible(fields[i]) : "<none>";
    }

    fs::path dir_;
    int status_ = -1;
};

}  // namespace

TEST(SortableText, NumbersSortAsTextInTheirOwnOrder) {
    const double values[] = {-1e9, -273.15, -20, -10, -9.9, -5, -0.5, 0, 0.1, 0.5, 1, 1.99, 2, 9.99, 10,
                             99.5, 100, 1000, 65535, 1e6, 12345678, 1e30};
    std::string previous;
    for (const double v : values) {
        const std::string text = sortable_text(Field::PixelMin, v);
        EXPECT_LT(std::strcmp(previous.c_str(), text.c_str()), 0) << v;
        previous = text;
    }
    // Whole numbers and decimals share a column's order.
    EXPECT_LT(sortable_text(Field::Gain, int64_t{-1}), sortable_text(Field::Gain, int64_t{0}));
    EXPECT_LT(sortable_text(Field::Stars, int64_t{999}), sortable_text(Field::Stars, int64_t{1000}));
    EXPECT_LT(sortable_text(Field::Dimensions, nux::PixelSize{9000, 10}),
              sortable_text(Field::Dimensions, nux::PixelSize{1000, 1000}));
}

TEST(SortableText, ShowsTheValueAndNothingElse) {
    EXPECT_EQ(visible(sortable_text(Field::Hfr, 2.4)), "2.40");
    EXPECT_EQ(visible(sortable_text(Field::SensorTemp, -10.0)), "-10.0");
    EXPECT_EQ(visible(sortable_text(Field::SensorTemp, -0.0)), "0.0");
    EXPECT_EQ(sortable_text(Field::SensorTemp, -0.0), sortable_text(Field::SensorTemp, 0.0));
    EXPECT_EQ(visible(sortable_text(Field::PixelMax, 65535.0)), "65535");
    EXPECT_EQ(visible(sortable_text(Field::Gain, int64_t{100})), "100");
    EXPECT_EQ(visible(sortable_text(Field::Dimensions, nux::PixelSize{6248, 4176})), "6248 × 4176");
    EXPECT_EQ(sortable_text(Field::DateObs, nux::UtcTime{1779499618000}), "2026-05-23 01:26:58");
    EXPECT_EQ(sortable_text(Field::Hfr, FieldValue{}), "");
    // Text keeps its own bytes, but can never break an answer into two.
    EXPECT_EQ(sortable_text(Field::Object, std::string("M\t31\nHa é")), "M 31 Ha é");
}

TEST_F(ColumnsHelper, AnswersEachFileInTurn) {
    std::vector<uint16_t> px(64 * 48, 1000);
    const fs::path good = dir_ / "line\nbreak \xC3\xA9.fits", junk = dir_ / "junk.fits", empty = dir_ / "empty.fits",
                   fifo = dir_ / "pipe.fits";
    ASSERT_FALSE(wst::write_synth_fits_u16((dir_ / "a.fits").string(), 64, 48, px,
                                           {{"OBJECT", "M 31"}, {"FILTER", "Ha"}},
                                           {{"EXPTIME", 300.5}, {"CCD-TEMP", -9.96}, {"GAIN", 100}}).empty());
    fs::rename(dir_ / "a.fits", good);
    std::ofstream(junk) << std::string(100000, 'x');
    std::ofstream(empty).flush();
    ASSERT_EQ(::mkfifo(fifo.c_str(), 0600), 0);

    const auto a = ask({good, junk, empty, fifo, dir_, dir_ / "missing.fits", good});
    ASSERT_EQ(a.size(), 7u);
    EXPECT_EQ(status_, 0);
    for (size_t i : {0u, 6u}) {
        ASSERT_EQ(a[i].size(), nux::kFieldCount);
        EXPECT_EQ(field(a[i], Field::Object), "M 31");
        EXPECT_EQ(field(a[i], Field::Filter), "Ha");
        EXPECT_EQ(field(a[i], Field::Exposure), "300.50");
        EXPECT_EQ(field(a[i], Field::SensorTemp), "-10.0");
        EXPECT_EQ(field(a[i], Field::Gain), "100");
        EXPECT_EQ(field(a[i], Field::Dimensions), "64 × 48");
        EXPECT_EQ(field(a[i], Field::Hfr), "");
    }
    for (size_t i = 1; i < 6; ++i) EXPECT_TRUE(a[i].empty()) << i;
}

TEST_F(ColumnsHelper, MeasuresOnlyWhenAsked) {
    const fs::path stars = dir_ / "stars.fits";
    ASSERT_FALSE(wst::write_synth_fits(stars.string(), wst::make_star_field(400, 300)).empty());
    auto a = ask({stars});
    ASSERT_EQ(a.size(), 1u);
    EXPECT_EQ(field(a[0], Field::Stars), "");

    a = ask({stars}, "--measure");
    ASSERT_EQ(a.size(), 1u);
    EXPECT_GT(std::atoi(field(a[0], Field::Stars).c_str()), 0);
    const std::string hfr = field(a[0], Field::Hfr);
    EXPECT_FALSE(hfr.empty());

    a = ask({stars});   // remembered
    ASSERT_EQ(a.size(), 1u);
    EXPECT_EQ(field(a[0], Field::Hfr), hfr);

    EXPECT_TRUE(ask({stars}, "--nonsense").empty());
    EXPECT_EQ(WEXITSTATUS(status_), 2);
}
