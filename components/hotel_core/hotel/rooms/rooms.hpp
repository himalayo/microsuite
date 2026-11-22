// Rooms, kept in RAM like users: what Arcturus's rooms table holds, and who is in each. They last until reboot. While a room is
// occupied (or someone is entering it) it holds its model, shared with other rooms of the same model (hotel/rooms/models.hpp).
//
// Room models are read-only data in Redis, loaded from the database's room_models by scripts/load_room_models.py:
//   room_models   hash name -> "door_x|door_y|door_dir|club_only|heightmap"   (heightmap rows separated by \r\n, as in the database)
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include "core/config.hpp"
#include "hotel/rooms/models.hpp"

namespace hotel {

struct User;

enum class RoomState : int32_t { Open = 0, Locked = 1, Password = 2, Invisible = 3 };  // Arcturus's RoomState

constexpr int32_t MAXIMUM_ROOMS_USER = 50;  // Arcturus's hotel.users.max.rooms
constexpr int32_t MAXIMUM_ROOMS_HC = 75;    // and hotel.users.max.rooms.hc
constexpr int32_t ROOM_MAX_USERS = 250;     // the most RequestCreateRoom takes
constexpr size_t ROOM_NAME_MIN_CHARS = 3;   // trimmed
constexpr size_t ROOM_NAME_MAX_CHARS = 25;
constexpr size_t ROOM_DESCRIPTION_MAX_CHARS = 128;

// A user in a room (Arcturus's RoomUnit, for users only).
struct RoomUnit {
    int32_t id = 0;  // the room's own numbering, from 0 (Arcturus's unitCounter)
    User* user = nullptr;
    int32_t x = 0, y = 0, z = 0;  // z is a tile height: no furniture to stand on yet
    int32_t head_rotation = 0, body_rotation = 0;
    int32_t rights_level = 0;  // the flatctrl status: Arcturus's RoomRightLevels

    // ---- walking (hotel/rooms/walking.hpp) ----
    // Where the next RoomUserStatus shows the unit: the tile it is stepping from, as Arcturus's previousLocation. Set to x, y, z
    // once the status is sent.
    int32_t prev_x = 0, prev_y = 0, prev_z = 0;
    int32_t goal_x = 0, goal_y = 0;
    std::vector<uint16_t> path;  // tiles (y * width + x) still to walk, the next one last
    bool moving = false;         // the "mv" status: stepping from prev to x, y, z
    bool leaving_by_door = false;  // stepped onto the door: out of the room on the next tick, as Arcturus's RoomUnitKick

    // ---- expressions (hotel/rooms/expressions.hpp) ----
    int32_t dance = 0;             // Arcturus's DanceType: 0 none, 1 to 4 the dances (5 is accepted too)
    std::optional<int32_t> sign;   // the "sign" status, shown on the next tick and then dropped
    bool sitting = false;          // the "sit 0.5" status, until the next step
    bool status_changed = false;   // send a RoomUserStatus on the next tick (a turn of the head)
    int32_t idle_ticks = 0;        // room ticks since the user last did something; idle past IDLE_TICKS
};

struct Room {
    int32_t id = 0;
    int32_t owner_id = 0;
    std::string owner_name;  // kept here, as Arcturus's rooms.owner_name, so a room shows its owner without looking them up
    std::string name;
    std::string description;
    std::string model;  // a room_models name
    RoomState state = RoomState::Open;
    std::string password;
    int32_t users_max = 25;
    int32_t category = 1;  // a navigator:flatcats id
    int32_t trade_mode = 0;
    int32_t score = 0;
    std::vector<std::string> tags;
    // The rooms table's defaults for what creating a room does not set.
    std::string paper_floor = "0.0";
    std::string paper_wall = "0.0";
    std::string paper_landscape = "0.0";
    int32_t wall_thickness = 0;
    int32_t floor_thickness = 0;
    int32_t wall_height = -1;
    bool hide_wall = false;
    bool allow_pets = false;
    int32_t mute_option = 0, kick_option = 0, ban_option = 0;  // who_can_mute, who_can_kick, who_can_ban
    int32_t chat_mode = 0, chat_weight = 1, chat_speed = 1, chat_distance = 50, chat_protection = 2;

    // ---- while occupied ----
    std::vector<RoomUnit> units;  // in the order they entered
    int32_t next_unit_id = 0;
    std::shared_ptr<const RoomModel> model_data;  // the model, while it is in use: see release_model_if_unused

    int32_t user_count() const { return int32_t(units.size()); }
    RoomUnit* unit_of(const User& u) {
        for (RoomUnit& unit : units)
            if (unit.user == &u) return &unit;
        return nullptr;
    }
};

class RoomStore {
public:
    // on_change(id) is called after a room is created or removed (hotel/persist saves it from it). Whatever changes a saved field of
    // a room later (its settings) must call changed(room) too.
    explicit RoomStore(std::function<void(int32_t)> on_change = {}) : on_change_(std::move(on_change)) {}
    RoomStore(const RoomStore&) = delete;
    RoomStore& operator=(const RoomStore&) = delete;

    // The new room, with the next id (ids are never reused), or nullptr when the hotel already has core::MAX_ROOMS.
    Room* create(int32_t owner_id, std::string_view owner_name, std::string_view name, std::string_view description, std::string_view model, int32_t category,
                 int32_t users_max, int32_t trade_mode);
    Room* find(int32_t id);
    const Room* find(int32_t id) const;
    bool remove(int32_t id);  // false when there is no such room
    size_t owned_by(int32_t user_id) const;
    void changed(const Room& room) {
        if (on_change_) on_change_(room.id);
    }

    // ---- for hotel/persist ----
    // A saved room with its saved id, to fill in; nullptr when the id is taken or not positive. Later ids come after it. No on_change.
    Room* restore(int32_t id);
    int32_t next_id() const { return next_id_; }  // ids below it are used or were
    void reserve_ids(int32_t next) { next_id_ = std::max(next_id_, next); }

    // Every room as a const Room&, oldest first. A room stays where it is until it is removed, so pointers to it last until then.
    auto all() const {
        return rooms_ | std::views::transform([](const std::unique_ptr<Room>& r) -> const Room& { return *r; });
    }
    auto all() {
        return rooms_ | std::views::transform([](std::unique_ptr<Room>& r) -> Room& { return *r; });
    }

private:
    std::function<void(int32_t)> on_change_;
    std::vector<std::unique_ptr<Room>> rooms_;
    int32_t next_id_ = 1;
};

// Arcturus's Room.compareTo, how every navigator list is ordered: most users first, then the oldest.
inline bool navigator_order(const Room* a, const Room* b) {
    if (a->user_count() != b->user_count()) return a->user_count() > b->user_count();
    return a->id < b->id;
}

// How many rooms the user may own: MAXIMUM_ROOMS_HC while in Habbo Club, MAXIMUM_ROOMS_USER otherwise.
int32_t max_rooms(const User& user, int64_t now_s);

}  // namespace hotel
