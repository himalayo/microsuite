#include "hotel/rooms/categories.hpp"

#include <algorithm>
#include <charconv>

namespace hotel {

namespace {

// The part of s before sep, taken off s; the whole of s when there is no sep.
std::string_view take(std::string_view& s, char sep) {
    const size_t end = s.find(sep);
    const std::string_view part = s.substr(0, end);
    s = end == std::string_view::npos ? std::string_view{} : s.substr(end + 1);
    return part;
}

bool to_int(std::string_view s, int32_t& out) {
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size();
}

bool to_flag(std::string_view s, bool& out) {
    if (s != "0" && s != "1") return false;
    out = s == "1";
    return true;
}

}  // namespace

bool parse_room_category(std::string_view id, std::string_view value, RoomCategory& out) {
    RoomCategory c;
    if (!to_int(id, c.id) || !to_int(take(value, '|'), c.min_rank) || !to_int(take(value, '|'), c.max_user_count) ||
        !to_flag(take(value, '|'), c.can_trade) || !to_flag(take(value, '|'), c.official) || !to_int(take(value, '|'), c.list_type) ||
        !to_int(take(value, '|'), c.order))
        return false;
    const size_t bar = value.find('|');
    if (bar == std::string_view::npos) return false;
    c.caption_save = value.substr(0, bar);
    c.caption = value.substr(bar + 1);  // last, so it may hold a '|'
    out = c;
    return true;
}

bool read_room_categories(const core::resp::Reply& reply, std::vector<RoomCategory>& out) {
    if (reply.type != core::resp::Reply::Type::Array || reply.items.size() % 2 != 0) return false;
    for (size_t i = 0; i < reply.items.size(); i += 2) {
        RoomCategory c;
        if (reply.items[i].is_bulk() && reply.items[i + 1].is_bulk() && parse_room_category(reply.items[i].str, reply.items[i + 1].str, c))
            out.push_back(c);
    }
    std::ranges::sort(out, [](const RoomCategory& a, const RoomCategory& b) { return a.id > b.id; });  // Arcturus's compareTo
    return true;
}

}  // namespace hotel
