#include "fits_core/fits_headers.h"
#include "fits_core/fits_image.h"

#include "number_text.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace fitsx {

std::string trim_fits_value(std::string_view raw) {
    auto begin = raw.begin();
    auto end = raw.end();
    while (begin != end && std::isspace(static_cast<unsigned char>(*begin))) ++begin;
    while (end != begin && std::isspace(static_cast<unsigned char>(*(end - 1)))) --end;
    std::string s(begin, end);
    if (s.size() >= 2 && s.front() == '\'' && s.back() == '\'') {
        s = s.substr(1, s.size() - 2);
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
            s.pop_back();
        }
    }
    return s;
}

namespace {

bool key_equal_ci(std::string_view a, const char* b) {
    const size_t bn = std::strlen(b);
    if (a.size() != bn) return false;
    for (size_t i = 0; i < bn; ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::toupper(ca) != std::toupper(cb)) return false;
    }
    return true;
}

}  // namespace

const char* FitsImage::find_header(const char* key) const noexcept {
    if (!key) return nullptr;
    for (const auto& h : headers) {
        if (key_equal_ci(h.key, key)) return h.value.c_str();
    }
    return nullptr;
}

bool FitsImage::find_header(const char* key, std::string& out) const {
    const char* p = find_header(key);
    if (!p) return false;
    out = p;
    return true;
}

bool FitsImage::find_header_double(const char* key, double& out) const noexcept {
    const char* p = find_header(key);
    if (!p) return false;
    return parse_double_prefix(p, out) != 0;
}

bool FitsImage::find_header_int(const char* key, long& out) const noexcept {
    const char* p = find_header(key);
    if (!p) return false;
    char* end = nullptr;
    const long v = std::strtol(p, &end, 10);
    if (end == p) return false;
    out = v;
    return true;
}

namespace {

// Days from 1970-01-01 to a proleptic Gregorian date (Howard Hinnant's
// days_from_civil). Valid for the whole range accepted below.
int64_t days_from_civil(int y, int m, int d) noexcept {
    y -= m <= 2;
    const int64_t era = y / 400;                       // y > 0 here
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

int days_in_month(int y, int m) noexcept {
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    return (m == 2 && leap) ? 29 : kDays[m - 1];
}

}  // namespace

std::optional<int64_t> parse_dateobs_to_filetime(std::string_view value) {
    int Y = 0, M = 0, D = 0, h = 0, m = 0;
    double s = 0.0;

    char buf[64] = {0};
    const size_t n = std::min(value.size(), sizeof(buf) - 1);
    std::memcpy(buf, value.data(), n);

    int seconds_at = 0;
    const int matched = std::sscanf(buf, "%4d-%2d-%2dT%2d:%2d:%n",
                                    &Y, &M, &D, &h, &m, &seconds_at);
    if (matched < 3) return std::nullopt;
    if (seconds_at > 0) parse_double_prefix(buf + seconds_at, s);

    if (Y < 1601 || M < 1 || M > 12 || D < 1 || D > days_in_month(Y, M)) return std::nullopt;
    if (h < 0 || h > 23 || m < 0 || m > 59 || !(s >= 0.0 && s < 60.0)) return std::nullopt;

    // FILETIME: 100 ns ticks since 1601-01-01, at millisecond resolution.
    constexpr int64_t kDays1601To1970 = 134774;
    const int64_t days = days_from_civil(Y, M, D) + kDays1601To1970;
    const int whole_s = static_cast<int>(s);
    const int64_t ms = (((days * 24 + h) * 60 + m) * 60 + whole_s) * 1000 +
                       static_cast<int64_t>((s - whole_s) * 1000.0);
    return ms * 10000;
}

}  // namespace fitsx
