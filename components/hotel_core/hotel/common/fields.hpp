// Reading the lines of the hotel's data as Redis keeps it (the catalog's, the talent tracks', ...): tab-separated fields, lists in
// chunks of lines, and Java's String.split for the texts within.
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/resp.hpp"

namespace hotel {

// The field after the last one read, up to the next tab.
class Fields {
public:
    explicit Fields(std::string_view line) : rest_(line) {}
    bool done() const { return done_; }
    std::string_view next();
    std::optional<int32_t> next_i32();  // the next field as a whole decimal int32, or nullopt (and the field is used either way)
    std::optional<bool> next_flag();    // "0" or "1"

private:
    std::string_view rest_;
    bool done_ = false;
};

// Every line of a chunked list (catalog:index, catalog:offers:<id>): the chunks are bulks of whole lines, each ended by '\n'. A reply
// that is not an array of bulks has no lines.
template <class F>
void for_each_line(const core::resp::Reply& chunks, F&& f) {
    if (chunks.type != core::resp::Reply::Type::Array) return;
    for (const core::resp::Reply& c : chunks.items) {
        if (c.type != core::resp::Reply::Type::Bulk) continue;
        std::string_view s = c.str;
        while (!s.empty()) {
            const size_t nl = s.find('\n');
            f(s.substr(0, nl));
            s = nl == std::string_view::npos ? std::string_view{} : s.substr(nl + 1);
        }
    }
}

// A whole decimal int32, or nullopt.
std::optional<int32_t> to_i32(std::string_view s);

// Java's String.split, which the layouts use on texts: a string with no separator is itself; trailing empty parts are dropped.
std::vector<std::string_view> java_split(std::string_view s, std::string_view separator);

}  // namespace hotel
