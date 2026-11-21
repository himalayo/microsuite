// What a user does in a room besides walking, as Arcturus's room user events:
//   Talk, Shout, Whisper: Room.talk. Talk is heard within the room's chat distance (by the owner from anywhere), a shout by everyone,
//     a whisper by its target and staff with acc_see_whispers. A ranked user's chat goes out between two RoomUserNameChanged, the
//     first with the rank's prefix. More than 5 messages lately (the room's chat protection, 2 by default) mutes for 30 seconds,
//     longer each time; one message is forgotten a second.
//   StartTyping, StopTyping; Dance (0 to 5); Action (wave and the like; 5 goes idle); Sign (shown on the next room tick); Sit (until
//     the next step); LookAt (turns the head, and the body when standing).
//   Idle: a user who does nothing for 300 room ticks (150 s) is idle; for 900, and not the owner, put out of the room.
// Not yet: chat commands, the word filter, ignoring users, muted rooms, tents, wired.
#pragma once

#include <cstdint>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

constexpr size_t CHAT_MAX_LENGTH = 100;   // hotel.chat.max.length
constexpr int32_t FLOOD_MUTE_S = 30;      // hotel.flood.mute.time
constexpr int32_t IDLE_TICKS = 300;       // hotel.roomuser.idle.cycles
constexpr int32_t IDLE_KICK_TICKS = 900;  // hotel.roomuser.idle.cycles.kick

// [str message][int32 bubble], the bubble optional (Arcturus falls back to the normal one).
bool on_talk(Connection& c, Reader& r);
bool on_shout(Connection& c, Reader& r);
// [str "name message"][int32 bubble]
bool on_whisper(Connection& c, Reader& r);
bool on_typing(Connection& c, bool typing);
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

// The room tick's part (from hotel/rooms/walking.cpp): counts the unit's idle ticks, telling the room when it turns idle. True when the
// unit has been idle long enough to be put out.
bool tick_idle(Room& room, RoomUnit& unit);
// Every other room tick: one message of the user's flood count forgotten.
void forget_chat(User& user);

}  // namespace hotel
