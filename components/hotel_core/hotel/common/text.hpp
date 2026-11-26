// Small text helpers for what clients send: ASCII case folding (usernames and room names compare as MySQL's usual collation does,
// for ASCII), and UTF-8 lengths and cuts that never split a character.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>

namespace hotel::text {

inline char lower(char ch) { return char(std::tolower(static_cast<unsigned char>(ch))); }

inline char upper(char ch) { return char(std::toupper(static_cast<unsigned char>(ch))); }
// s in ASCII lower or upper case.
inline std::string lowered(std::string s) {
    for (char& ch : s) ch = lower(ch);
    return s;
}
inline std::string uppered(std::string s) {
    for (char& ch : s) ch = upper(ch);
    return s;
}

inline bool iequals(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char x, char y) { return lower(x) == lower(y); });
}
// As Java's contains, of lowered strings: every string contains "" (ranges::search finds it as an empty match, at the start).
inline bool icontains(std::string_view s, std::string_view part) {
    return part.empty() || !std::ranges::search(s, part, [](char x, char y) { return lower(x) == lower(y); }).empty();
}
inline bool istarts_with(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && iequals(s.substr(0, prefix.size()), prefix);
}

inline bool is_continuation(char ch) { return (static_cast<unsigned char>(ch) & 0xC0) == 0x80; }

// The number of characters (code points) in s: what Java's length() counts, for characters outside the astral planes.
inline size_t chars(std::string_view s) {
    return size_t(std::ranges::count_if(s, [](char ch) { return !is_continuation(ch); }));
}

// s cut to at most n characters, as Java's substring cuts Arcturus's strings.
inline std::string_view cut_chars(std::string_view s, size_t n) {
    size_t count = 0;
    for (size_t i = 0; i < s.size(); i++) {
        if (is_continuation(s[i])) continue;
        if (count++ == n) return s.substr(0, i);
    }
    return s;
}

// s cut to at most n bytes, without splitting a character.
inline std::string_view cut_bytes(std::string_view s, size_t n) {
    if (s.size() <= n) return s;
    while (n > 0 && is_continuation(s[n])) n--;
    return s.substr(0, n);
}

// s without spaces, tabs and line breaks at either end, as Java's trim() (ASCII only, which is what trim takes off).
inline std::string_view trim(std::string_view s) {
    while (!s.empty() && static_cast<unsigned char>(s.front()) <= ' ') s.remove_prefix(1);
    while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') s.remove_suffix(1);
    return s;
}

}  // namespace hotel::text
