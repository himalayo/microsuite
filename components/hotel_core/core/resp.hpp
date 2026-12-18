// RESP2, the Redis protocol: encoding commands and reading replies. Only the C++ standard library, so the host tests cover it.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "core/config.hpp"

namespace core::resp {

// A command as Redis expects it: an array of bulk strings.
inline std::string encode(const std::vector<std::string>& args) {
    std::string out = "*" + std::to_string(args.size()) + "\r\n";
    for (const std::string& a : args) {
        out += "$" + std::to_string(a.size()) + "\r\n";
        out += a;
        out += "\r\n";
    }
    return out;
}

struct Reply {
    enum class Type { Nil, Status, Error, Integer, Bulk, Array };
    Type type = Type::Nil;
    std::string str;  // Status, Error and Bulk
    int64_t integer = 0;
    std::vector<Reply> items;  // Array

    bool is_bulk() const { return type == Type::Bulk; }
};

// Limits a reply must stay within (core/config.hpp). A longer string, up to the longest Redis sends (its proto-max-bulk-len), is read
// past and given as an Error reply in its place (TOO_LONG): one long value, a record grown past what the hotel reads, costs only
// itself, and the connection goes on. Anything else bigger is a protocol error.
constexpr size_t MAX_BULK = RESP_MAX_BULK;
constexpr size_t MAX_ITEMS = RESP_MAX_ITEMS;
constexpr int64_t REDIS_MAX_BULK = 512 * 1024 * 1024;
constexpr std::string_view TOO_LONG = "ERR longer than the hotel reads";
constexpr int MAX_DEPTH = 4;

// Reads one reply from src, which provides
//   bool line(std::string& out)          the next line, without its \r\n
//   bool exact(size_t n, std::string& out) the next n bytes
// Both return false when the connection fails. False on a failure or a malformed reply: the connection is then unusable.
template <class Source>
bool read_reply(Source& src, Reply& out, int depth = 0) {
    std::string line;
    if (depth > MAX_DEPTH || !src.line(line) || line.empty()) return false;
    const char kind = line[0];
    const std::string_view rest = std::string_view(line).substr(1);

    auto to_int = [&](int64_t& v) {
        if (rest.empty()) return false;
        std::string s(rest);
        char* end = nullptr;
        v = std::strtoll(s.c_str(), &end, 10);
        return end && *end == '\0';
    };

    out = Reply{};
    switch (kind) {
        case '+':
        case '-':
            out.type = kind == '+' ? Reply::Type::Status : Reply::Type::Error;
            out.str = std::string(rest);
            return true;
        case ':':
            out.type = Reply::Type::Integer;
            return to_int(out.integer);
        case '$': {
            int64_t n;
            if (!to_int(n) || n < -1 || n > REDIS_MAX_BULK) return false;
            if (n == -1) return true;  // nil
            std::string data;
            if (n > int64_t(MAX_BULK)) {
                std::string tail;  // the last two bytes read, which must be its \r\n
                for (size_t left = size_t(n) + 2; left > 0;) {
                    const size_t part = std::min<size_t>(left, 4096);
                    if (!src.exact(part, data)) return false;
                    tail = data.size() >= 2 ? data.substr(data.size() - 2) : tail.substr(tail.empty() ? 0 : 1) + data;
                    left -= part;
                }
                if (tail != "\r\n") return false;
                out.type = Reply::Type::Error;
                out.str = std::string(TOO_LONG);
                return true;
            }
            if (!src.exact(size_t(n) + 2, data) || data[size_t(n)] != '\r' || data[size_t(n) + 1] != '\n') return false;
            data.resize(size_t(n));
            out.type = Reply::Type::Bulk;
            out.str = std::move(data);
            return true;
        }
        case '*': {
            int64_t n;
            if (!to_int(n) || n < -1 || n > int64_t(MAX_ITEMS)) return false;
            if (n == -1) return true;  // nil
            out.type = Reply::Type::Array;
            out.items.resize(size_t(n));
            for (Reply& item : out.items)
                if (!read_reply(src, item, depth + 1)) return false;
            return true;
        }
        default:
            return false;
    }
}

}  // namespace core::resp
