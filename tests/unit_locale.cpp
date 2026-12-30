// FITS numbers always use a decimal point. Qt switches the process to the
// user's locale, so under a French or German desktop any strtod/printf left in
// the header code would silently read "300.5" as 300.

#include "fits_core/fits_headers.h"
#include "fits_core/fits_image.h"

#include "number_text.h"

#include <gtest/gtest.h>

#include <clocale>
#include <cstdlib>
#include <string>

namespace {

class DecimalCommaLocale : public ::testing::Test {
protected:
    void SetUp() override {
        saved_ = std::setlocale(LC_ALL, nullptr);
        for (const char* name : {"fr_FR.utf8", "fr_FR.UTF-8", "de_DE.utf8", "de_DE.UTF-8", "French_France"}) {
            if (std::setlocale(LC_ALL, name)) break;
        }
        if (std::strtod("1,5", nullptr) != 1.5) GTEST_SKIP() << "no decimal-comma locale installed";
    }
    void TearDown() override { std::setlocale(LC_ALL, saved_.c_str()); }
private:
    std::string saved_;
};

}  // namespace

TEST_F(DecimalCommaLocale, HeaderNumbersKeepTheirDecimals) {
    fitsx::FitsImage img;
    img.headers = {{"EXPTIME", "300.5", ""}, {"CCD-TEMP", "-10.25", ""}, {"GAIN", "+1.5e2", ""}};
    double v = 0.0;
    ASSERT_TRUE(img.find_header_double("EXPTIME", v));  EXPECT_DOUBLE_EQ(v, 300.5);
    ASSERT_TRUE(img.find_header_double("CCD-TEMP", v)); EXPECT_DOUBLE_EQ(v, -10.25);
    ASSERT_TRUE(img.find_header_double("GAIN", v));     EXPECT_DOUBLE_EQ(v, 150.0);
}

TEST_F(DecimalCommaLocale, DateObsKeepsItsFraction) {
    const auto whole = fitsx::parse_dateobs_to_filetime("2024-01-15T12:34:56");
    const auto half  = fitsx::parse_dateobs_to_filetime("2024-01-15T12:34:56.5");
    ASSERT_TRUE(whole && half);
    EXPECT_EQ(*half - *whole, 5000000);
}

TEST_F(DecimalCommaLocale, WrittenNumbersUseAPoint) {
    EXPECT_EQ(fitsx::format_general(2.8, 6), "2.8");
}

TEST(NumberText, MatchesPrintfGeneral) {
    EXPECT_EQ(fitsx::format_general(300.0, 6), "300");
    EXPECT_EQ(fitsx::format_general(0.000125, 6), "0.000125");
    EXPECT_EQ(fitsx::format_general(1.0 / 3.0, 6), "0.333333");
    EXPECT_EQ(fitsx::format_general(1234567.0, 6), "1.23457e+06");
}

TEST(NumberText, ReportsWhatItConsumed) {
    double v = -1.0;
    EXPECT_EQ(fitsx::parse_double_prefix("  1.5 s", v), 5u);  EXPECT_DOUBLE_EQ(v, 1.5);
    EXPECT_EQ(fitsx::parse_double_prefix("", v), 0u);
    EXPECT_EQ(fitsx::parse_double_prefix("abc", v), 0u);
    EXPECT_EQ(fitsx::parse_double_prefix("+-1", v), 0u);
}
