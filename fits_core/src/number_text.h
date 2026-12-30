#pragma once

// Number <-> text conversions that ignore the process locale.
//
// strtod, sscanf("%lf") and printf("%g") follow LC_NUMERIC, and Qt switches the
// process to the user's locale at startup. Under a locale with a decimal comma
// they then read "300.5" as 300 and write "2,8" -- so FITS values, which always
// use a point, must never go through them.

#include <charconv>
#include <string>
#include <string_view>
#include <system_error>

namespace fitsx {

// Parse a leading floating-point number, skipping leading blanks and one '+'
// like strtod does. Returns the number of characters consumed, 0 if none.
inline size_t parse_double_prefix(std::string_view s, double& out) noexcept {
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || (s[i] >= '\t' && s[i] <= '\r'))) ++i;
    if (i < s.size() && s[i] == '+') {
        ++i;
        if (i < s.size() && s[i] == '-') return 0;
    }
    double v = 0.0;
    const auto r = std::from_chars(s.data() + i, s.data() + s.size(), v);
    if (r.ec != std::errc{}) return 0;
    out = v;
    return static_cast<size_t>(r.ptr - s.data());
}

// Same text as printf("%.<precision>g").
inline std::string format_general(double v, int precision) {
    char b[64];
    const auto r = std::to_chars(b, b + sizeof(b), v, std::chars_format::general, precision);
    return r.ec == std::errc{} ? std::string(b, r.ptr) : std::string();
}

}  // namespace fitsx
