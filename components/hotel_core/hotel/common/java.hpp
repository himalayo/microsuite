// Numbers written as Arcturus's Java writes them, where the client reads them as text.
#pragma once

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace hotel::java {

// Java's Double.toString: the shortest digits that read back as the same double; from 10^-3 up to 10^7 as a plain decimal with at
// least one digit after the point ("0.0", "1.5", "40.0"), otherwise as d.ddd with an exponent ("1.0E-6", "1.0E7"). NaN and the
// infinities as Java writes them.
inline std::string double_string(double d) {
    if (std::isnan(d)) return "NaN";
    if (std::isinf(d)) return d > 0 ? "Infinity" : "-Infinity";
    if (d == 0) return std::signbit(d) ? "-0.0" : "0.0";
    // The shortest round-trip digits, as d.ddde±x.
    char buf[64];
    const auto [end, ec] = std::to_chars(buf, buf + sizeof buf, d, std::chars_format::scientific);
    if (ec != std::errc{}) return "0.0";
    std::string s(buf, end);
    std::string sign;
    if (s[0] == '-') {
        sign = "-";
        s.erase(0, 1);
    }
    const size_t e = s.find('e');
    const int exponent = std::atoi(s.c_str() + e + 1);
    std::string digits = s.substr(0, e);
    if (digits.size() > 1) digits.erase(1, 1);  // drop the point: the significant digits, the first before it
    const double magnitude = std::fabs(d);
    if (magnitude >= 1e-3 && magnitude < 1e7) {
        std::string out;
        if (exponent < 0) {
            out = "0." + std::string(size_t(-exponent - 1), '0') + digits;
        } else {
            const size_t whole = size_t(exponent) + 1;
            if (digits.size() <= whole) {
                out = digits + std::string(whole - digits.size(), '0') + ".0";
            } else {
                out = digits.substr(0, whole) + "." + digits.substr(whole);
            }
        }
        return sign + out;
    }
    std::string mantissa = digits.substr(0, 1) + "." + (digits.size() > 1 ? digits.substr(1) : "0");
    return sign + mantissa + "E" + std::to_string(exponent);
}

// Java's Integer.parseInt, for what Arcturus reads that way: decimal, all of s, in range. False (out untouched) otherwise, where Java
// throws.
inline bool parse_int(std::string_view s, int32_t& out) {
    int32_t v = 0;
    const char* begin = s.data();
    if (!s.empty() && s[0] == '+') begin++;  // Java takes a leading '+'
    const auto [end, ec] = std::from_chars(begin, s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size() || begin == s.data() + s.size()) return false;
    out = v;
    return true;
}

// Java's String.split by one character: the pieces between separators, without the empty ones at the end; "" gives [""].
inline std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); i++) {
        if (i == s.size() || s[i] == sep) {
            parts.emplace_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    while (!parts.empty() && parts.back().empty()) parts.pop_back();
    if (parts.empty()) parts.emplace_back();
    return parts;
}

}  // namespace hotel::java
