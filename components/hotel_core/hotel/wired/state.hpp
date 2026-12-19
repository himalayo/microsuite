// What the wired module keeps on each room (wired_of(room)), the room knowing nothing of it: each box's settings, saved with the
// room; what its wired heard, for the next tick; the effects waiting for their delay; and its stacks, found from the furniture.
#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "hotel/rooms/rooms.hpp"
#include "hotel/wired/engine.hpp"

namespace hotel {

struct RoomWired {
    // What a box is set to, by item id: saved with the room, forgotten when the box is picked up (Arcturus's onPickUp). Each kind
    // reads its own: ints, text and items as its dialog sends them, and a delay in half seconds.
    struct Box {
        std::vector<int32_t> ints;
        std::string text;
        std::vector<int32_t> items;
        int32_t delay = 0;
    };
    std::map<int32_t, Box> boxes;

    // Heard, for the next wired tick (hear_wired); at most core::WIRED_MAX_QUEUED (not saved).
    std::deque<WiredEvent> queue;

    // Effects waiting for their delay, and the event they go off for; at most core::WIRED_MAX_DELAYED (not saved).
    struct Delayed {
        int64_t due_ms = 0;
        int32_t effect_id = 0;
        WiredEvent event;
    };
    std::vector<Delayed> delayed;

    // The boxes on each floor tile, by role, in the order placed: a stack. Found again when the room's furniture has changed since
    // (RoomItems::version), on the first question after.
    struct Stack {
        std::vector<int32_t> triggers, conditions, effects;
    };
    std::unordered_map<uint32_t, Stack> stacks;  // by tile, y << 16 | x
    std::vector<int32_t> triggers;               // every trigger on the floor, in the order placed
    uint64_t indexed = UINT64_MAX;               // the furniture's version they were found at
};

// The room's, made the first time it is asked for (Room::module_state, hotel/common/states.hpp).
inline RoomWired& wired_of(Room& room) { return room.module_state<RoomWired>(); }
inline const RoomWired& wired_of(const Room& room) { return room.module_state<RoomWired>(); }

}  // namespace hotel
