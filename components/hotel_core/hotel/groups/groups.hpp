// The hotel's groups, kept in RAM like rooms, and the badge colours they are shown with.
//
// A group's badge parts are read-only data in Redis, loaded from the database's guilds_elements by scripts/load_group_parts.py:
//   group_parts:<type>   hash id -> "firstvalue|secondvalue", for each type: base, symbol, base_color, symbol_color, background_color
// The two colour lists are kept here once there is a group (GroupColours), as Arcturus keeps them all: a group's list and profile
// entries show its colours by value.
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

#include "hotel/groups/group.hpp"

namespace hotel {

// The symbol and background colours, by part id: six hex digits each.
class GroupColours {
public:
    std::string_view symbol(int32_t id) const { return find(symbol_, id); }
    std::string_view background(int32_t id) const { return find(background_, id); }
    bool loaded() const { return loaded_; }
    bool loading = false;  // asked of Redis (hotel/groups/parts.hpp)

    void set(std::map<int32_t, std::string> symbol, std::map<int32_t, std::string> background) {
        symbol_ = std::move(symbol);
        background_ = std::move(background);
        loaded_ = true;
    }

private:
    static std::string_view find(const std::map<int32_t, std::string>& m, int32_t id) {
        const auto it = m.find(id);
        return it == m.end() ? std::string_view{} : std::string_view{it->second};
    }
    std::map<int32_t, std::string> symbol_, background_;
    bool loaded_ = false;
};

class GroupStore {
public:
    // on_change(id) is called after a group is created or removed, and whenever changed(group) is: hotel/persist saves it from it.
    explicit GroupStore(std::function<void(int32_t)> on_change = {}) : on_change_(std::move(on_change)) {}
    GroupStore(const GroupStore&) = delete;
    GroupStore& operator=(const GroupStore&) = delete;

    // A new group with the next id (ids are never reused). Who is in it and its room are hotel/groups/membership.hpp's.
    Group& create();
    Group* find(int32_t id);
    const Group* find(int32_t id) const;
    bool remove(int32_t id);  // false when there is no such group
    void changed(const Group& g) {
        if (on_change_) on_change_(g.id);
    }

    // ---- for hotel/persist ----
    // A saved group with its saved id, to fill in; nullptr when the id is taken or not positive. Later ids come after it.
    Group* restore(int32_t id);
    int32_t next_id() const { return next_id_; }
    void reserve_ids(int32_t next) { next_id_ = std::max(next_id_, next); }

    // Every group, by id. A group stays where it is until it is removed, so pointers to it last until then.
    auto all() const { return groups_ | std::views::values; }
    auto all() { return groups_ | std::views::values; }
    size_t size() const { return groups_.size(); }

    GroupColours colours;

private:
    std::function<void(int32_t)> on_change_;
    std::map<int32_t, Group> groups_;
    int32_t next_id_ = 1;
};

}  // namespace hotel
