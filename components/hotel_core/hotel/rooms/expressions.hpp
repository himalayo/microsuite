// What a user shows in a room, as Arcturus's room user events: Dance (0 to 5); Action (wave and the like; 5 goes idle); Respect
// (a thumbs up, for someone else in the room); Sign (shown on the next room tick); Sit (until the next step); LookAt (turns the
// head, and the body when standing).
// Idle: a user who does nothing for 300 room ticks (150 s) is idle; for 900, and not the owner, put out of the room.
#pragma once

#include <cstdint>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

constexpr int32_t IDLE_TICKS = 300;       // hotel.roomuser.idle.cycles
constexpr int32_t IDLE_KICK_TICKS = 900;  // hotel.roomuser.idle.cycles.kick

// Arcturus's Room.dance: told only when it changes.
void set_dance(Room& room, RoomUnit& unit, int32_t dance);

// [int32 dance]
bool on_dance(Hotel& h, Connection& c, Reader& r);
// [int32 action]
bool on_action(Hotel& h, Connection& c, Reader& r);
// [int32 user id]: as Arcturus's Habbo.respect, one of the user's respects to give goes to that user, when in the same room:
// RoomUserRespect with their respects received and a thumbs up to the room, RespectGiven, then the giver stops idling and dancing.
bool on_respect(Hotel& h, Connection& c, Reader& r);
// [int32 sign]
bool on_sign(Hotel& h, Connection& c, Reader& r);
bool on_sit(Hotel& h, Connection& c, Reader& r);
// [int32 x][int32 y]
bool on_look_at(Hotel& h, Connection& c, Reader& r);

constexpr int64_t EFFECT_FOR_EVER = INT64_MAX;

// Arcturus's Room.giveEffect: the unit wears the effect (0 for none) for that many seconds, and the room is told.
void give_effect(Room& room, RoomUnit& unit, int32_t effect, int64_t seconds, int64_t now_s);
// The room tick's part: an effect whose time is up comes off (Arcturus's cycle).
void tick_effect(Room& room, RoomUnit& unit, int64_t now_s);

// One unit's status, to the room, now.
void send_status(Room& room, RoomUnit& unit);
// Arcturus's canForcePosture: the unit may be made to sit or lie where it is (not in water).
bool can_force_posture(const Room& room, const RoomUnit& unit);
// Arcturus's makeSit: sat on the floor where it is, on a straight rotation, unless it already sits.
void make_sit(Room& room, RoomUnit& unit);
// Arcturus's makeStand: up off the floor or a chair, on a straight rotation (not off a bed one may also sit on).
void make_stand(Room& room, RoomUnit& unit);

// Arcturus's unIdle: the idle count starts again and everyone is told the unit is not idle (even when it was not).
void un_idle(Room& room, RoomUnit& unit);
bool is_idle(const RoomUnit& unit);

// The room tick's part: counts the unit's idle ticks, telling the room when it turns idle. True when the unit has been idle long
// enough to be put out.
bool tick_idle(Room& room, RoomUnit& unit);

}  // namespace hotel
