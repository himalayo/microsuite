// Achievement definitions live in Redis, loaded from the database's achievements table by scripts/load_achievements.py:
//   achievements   hash name -> "level:progress,level:progress,..."   progress is progress_needed; levels in ascending order
// Every login sends them all (InventoryAchievements), as Arcturus does: 126 achievements, about 13 KB.
#pragma once

#include <charconv>
#include <cstdint>
#include <string_view>
#include <vector>

#include "core/redis.hpp"
#include "core/resp.hpp"

namespace hotel {

struct User;

// One achievement, as views into a Redis reply: valid while the reply is.
struct AchievementLevels {
    std::string_view name;
    std::string_view levels;
};

// Calls fn(level, progress) for each pair in levels, in order. The number of pairs, or -1 when levels is not well-formed (then fn may
// have been called for the pairs before the fault).
template <class Fn>
int for_each_level(std::string_view levels, Fn&& fn) {
    int n = 0;
    while (!levels.empty()) {
        const size_t comma = levels.find(',');
        const std::string_view pair = levels.substr(0, comma);
        const size_t colon = pair.find(':');
        if (colon == std::string_view::npos) return -1;
        int32_t level, progress;
        const auto a = std::from_chars(pair.data(), pair.data() + colon, level);
        const auto b = std::from_chars(pair.data() + colon + 1, pair.data() + pair.size(), progress);
        if (a.ec != std::errc{} || a.ptr != pair.data() + colon || b.ec != std::errc{} || b.ptr != pair.data() + pair.size()) return -1;
        fn(level, progress);
        n++;
        if (comma == std::string_view::npos) break;
        levels = levels.substr(comma + 1);
        if (levels.empty()) return -1;  // a trailing comma
    }
    return n;
}

// The achievements in HGETALL achievements' reply. Entries whose levels are not well-formed, or empty, are left out. False when the
// reply is not an array of name, levels pairs.
inline bool read_achievements(const core::resp::Reply& reply, std::vector<AchievementLevels>& out) {
    if (reply.type != core::resp::Reply::Type::Array || reply.items.size() % 2 != 0) return false;
    for (size_t i = 0; i < reply.items.size(); i += 2) {
        const auto& name = reply.items[i];
        const auto& levels = reply.items[i + 1];
        if (!name.is_bulk() || !levels.is_bulk() || name.str.empty()) continue;
        if (for_each_level(levels.str, [](int32_t, int32_t) {}) > 0) out.push_back({name.str, levels.str});
    }
    return true;
}

// The name the client gets: without Arcturus's "ACH_" prefix, when there is one.
constexpr std::string_view badge_name(std::string_view name) { return name.starts_with("ACH_") ? name.substr(4) : name; }

// Sends InventoryAchievements to the user's connection once Redis has answered. When Redis cannot be reached, or its queue is full,
// it is sent empty (logged). Nothing is sent when the user has gone offline by then.
void send_inventory_achievements(User& user);

}  // namespace hotel
