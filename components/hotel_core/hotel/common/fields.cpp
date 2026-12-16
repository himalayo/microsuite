#include "hotel/common/fields.hpp"

#include <charconv>
#include <system_error>

namespace hotel {

std::string_view Fields::next() {
    if (done_) return {};
    const size_t tab = rest_.find('\t');
    std::string_view f = rest_.substr(0, tab);
    if (tab == std::string_view::npos) {
        rest_ = {};
        done_ = true;
    } else {
        rest_ = rest_.substr(tab + 1);
    }
    return f;
}

std::optional<int32_t> to_i32(std::string_view s) {
    int32_t v = 0;
    if (s.empty()) return std::nullopt;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
    return v;
}

std::optional<int32_t> Fields::next_i32() {
    if (done_) return std::nullopt;
    return to_i32(next());
}

std::optional<bool> Fields::next_flag() {
    if (done_) return std::nullopt;
    const std::string_view f = next();
    if (f == "0") return false;
    if (f == "1") return true;
    return std::nullopt;
}

std::vector<std::string_view> java_split(std::string_view s, std::string_view separator) {
    std::vector<std::string_view> parts;
    if (s.empty() || separator.empty()) return {s};
    size_t at = 0;
    while (true) {
        const size_t next = s.find(separator, at);
        parts.push_back(s.substr(at, next == std::string_view::npos ? std::string_view::npos : next - at));
        if (next == std::string_view::npos) break;
        at = next + separator.size();
    }
    while (!parts.empty() && parts.back().empty()) parts.pop_back();
    return parts;
}

}  // namespace hotel
