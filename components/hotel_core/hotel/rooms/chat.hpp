// Room chat, as Arcturus's Room.talk: talk is heard within the room's chat distance (by the owner from anywhere), a shout by
// everyone, a whisper by its target and staff with acc_see_whispers. A ranked user's chat goes out between two RoomUserNameChanged,
// the first with the rank's prefix. More than 5 messages lately (the room's chat protection, 2 by default) mutes for 30 seconds,
// longer each time; one message is forgotten a second. Typing shows to everyone.
// Something said aloud is heard first by the room's wired (UnitSaying), which may take it.
// A line a client of the API intercepts (the chat commands) waits for it first (hotel/rooms/api.hpp).
// Not yet: the hotel's word filter, tents.
#pragma once

#include <cstddef>
#include <cstdint>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

constexpr size_t CHAT_MAX_LENGTH = 100;  // hotel.chat.max.length
constexpr int32_t FLOOD_MUTE_S = 30;     // hotel.flood.mute.time

// Arcturus's RoomChatMessage.checkEmotion: the face the message shows (0 for none).
int32_t chat_emotion(std::string_view message);

// [str message][int32 bubble], the bubble optional (Arcturus falls back to the normal one).
bool on_talk(Hotel& h, Connection& c, Reader& r);
bool on_shout(Hotel& h, Connection& c, Reader& r);
// [str "name message"][int32 bubble]
bool on_whisper(Hotel& h, Connection& c, Reader& r);
// Typing, or not any more: shown to the room.
bool on_start_typing(Hotel& h, Connection& c, Reader& r);
bool on_stop_typing(Hotel& h, Connection& c, Reader& r);

// A line said aloud as talk() goes on once no client of the API took it (hotel/rooms/api.hpp): wired hears it, the flood count goes
// up, and the room hears it. message as it is said (filtered, trimmed).
void say_aloud(Hotel& h, Room& room, RoomUnit& unit, std::string message, int32_t emotion, int32_t bubble, bool shout);

// Arcturus's Habbo.mute: the user says nothing anywhere for seconds more (from now, when not muted), and is told how long, twice
// (FloodCounter, RemainingMute). Not for staff with acc_nomute. (Arcturus also sends the user's room IgnoreResult 2, which Nitro
// takes for "ignored": not here.)
void mute_user(User& u, int32_t seconds);

// The seconds of the user's mute left, 0 when they may talk (Arcturus's HabboStats.remainingMuteTime).
int32_t mute_left(const User& u);

// Every other room tick: one message of the user's flood count forgotten.
void forget_chat(User& user);

}  // namespace hotel
