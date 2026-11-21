// Rooms, kept in RAM like users: what Arcturus's rooms table holds for a room that nobody has to be in. They last until reboot.
// What is in a room while people are in it (units, furniture, the heightmap) is not here yet: nobody can enter one.
//
// Room models are read-only data in Redis, loaded from the database's room_models by scripts/load_room_models.py:
//   room_models   hash name -> "door_x|door_y|door_dir|club_only|heightmap"   (heightmap rows separated by \r\n, as in the database)
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include "core/config.hpp"

namespace hotel {

struct User;

enum class RoomState : int32_t { Open = 0, Locked = 1, Password = 2, Invisible = 3 };  // Arcturus's RoomState

constexpr int32_t MAXIMUM_ROOMS_USER = 50;  // Arcturus's hotel.users.max.rooms
constexpr int32_t MAXIMUM_ROOMS_HC = 75;    // and hotel.users.max.rooms.hc
constexpr int32_t ROOM_MAX_USERS = 250;     // the most RequestCreateRoom takes
constexpr size_t ROOM_NAME_MIN_CHARS = 3;   // trimmed
constexpr size_t ROOM_NAME_MAX_CHARS = 25;
constexpr size_t ROOM_DESCRIPTION_MAX_CHARS = 128;

struct Room {
    int32_t id = 0;
    int32_t owner_id = 0;  // a user's id: the owner's name is read from g_users when sent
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

    // How many users are in the room. 0 until rooms can be entered.
    int32_t user_count() const { return 0; }
};

class RoomStore {
public:
    // The new room, with the next id (ids are never reused), or nullptr when the hotel already has core::MAX_ROOMS.
    Room* create(int32_t owner_id, std::string_view name, std::string_view description, std::string_view model, int32_t category,
                 int32_t users_max, int32_t trade_mode);
    Room* find(int32_t id);
    const Room* find(int32_t id) const;
    bool remove(int32_t id);  // false when there is no such room
    size_t owned_by(int32_t user_id) const;

    // Every room as a const Room&, oldest first. A room stays where it is until it is removed, so pointers to it last until then.
    auto all() const {
        return rooms_ | std::views::transform([](const std::unique_ptr<Room>& r) -> const Room& { return *r; });
    }

private:
    std::vector<std::unique_ptr<Room>> rooms_;
    int32_t next_id_ = 1;
};

extern RoomStore g_rooms;

// Arcturus's Room.compareTo, how every navigator list is ordered: most users first, then the oldest.
inline bool navigator_order(const Room* a, const Room* b) {
    if (a->user_count() != b->user_count()) return a->user_count() > b->user_count();
    return a->id < b->id;
}

// How many rooms the user may own: MAXIMUM_ROOMS_HC while in Habbo Club, MAXIMUM_ROOMS_USER otherwise.
int32_t max_rooms(const User& user, int64_t now_s);

}  // namespace hotel
