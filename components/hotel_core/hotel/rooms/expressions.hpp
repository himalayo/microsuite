// What a user shows in a room, as Arcturus's room user events: Dance (0 to 5); Action (wave and the like; 5 goes idle); Sign
// (shown on the next room tick); Sit (until the next step); LookAt (turns the head, and the body when standing).
// Idle: a user who does nothing for 300 room ticks (150 s) is idle; for 900, and not the owner, put out of the room.
#pragma once

#include <cstdint>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

constexpr int32_t IDLE_TICKS = 300;       // hotel.roomuser.idle.cycles
constexpr int32_t IDLE_KICK_TICKS = 900;  // hotel.roomuser.idle.cycles.kick

// [int32 dance]
bool on_dance(Connection& c, Reader& r);
// [int32 action]
bool on_action(Connection& c, Reader& r);
// [int32 sign]
bool on_sign(Connection& c, Reader& r);
bool on_sit(Connection& c);
// [int32 x][int32 y]
bool on_look_at(Connection& c, Reader& r);

// Arcturus's unIdle: the idle count starts again and everyone is told the unit is not idle (even when it was not).
void un_idle(Room& room, RoomUnit& unit);
bool is_idle(const RoomUnit& unit);

// The room tick's part: counts the unit's idle ticks, telling the room when it turns idle. True when the unit has been idle long
// enough to be put out.
bool tick_idle(Room& room, RoomUnit& unit);

}  // namespace hotel
