// The room tick, as Arcturus's Room.cycle, every 500 ms for each occupied room: those who stepped onto the door go out; idling and
// the chat flood count; signs shown; every unit's step; then one RoomUserStatus to the room with the units that changed.
#pragma once

#include <cstdint>

namespace hotel {

struct Hotel;

constexpr int64_t ROOM_TICK_US = 500000;  // Arcturus's room cycle

// One tick of every occupied room. Called every ROOM_TICK_US by the platform's timer, on the game thread.
void cycle_rooms(Hotel& h);

}  // namespace hotel
