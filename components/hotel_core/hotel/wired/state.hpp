// What the wired module keeps on each room (wired_of(room)), the room knowing nothing of it: each box's settings, saved with the
// room, and the effects waiting for their delay.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "hotel/rooms/rooms.hpp"

namespace hotel {

struct RoomWired {
    // What a box is set to, by item id: saved with the room, forgotten when the box is picked up (Arcturus's onPickUp). Each kind
    // reads its own: ints, text and items as its dialog sends them, and a delay in half seconds.
    struct Box {
        std::vector<int32_t> ints;
        std::string text;
        std::vector<int32_t> items;
        int32_t delay = 0;
        int64_t cooldown_ms = INT64_MIN / 2;  // when it last went off, on the hotel's clock (not saved); long ago until then
    };
    std::map<int32_t, Box> boxes;

    // Effects waiting for their delay, and what they go off for (not saved).
    struct Pending {
        int64_t due_ms = 0;
        int32_t effect_id = 0, unit_id = 0;
    };
    std::vector<Pending> pending;
};

// The room's, made the first time it is asked for (Room::module_state, hotel/common/states.hpp).
inline RoomWired& wired_of(Room& room) { return room.module_state<RoomWired>(); }
inline const RoomWired& wired_of(const Room& room) { return room.module_state<RoomWired>(); }

}  // namespace hotel
