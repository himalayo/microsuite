// Room chat, as Arcturus's Room.talk: talk is heard within the room's chat distance (by the owner from anywhere), a shout by
// everyone, a whisper by its target and staff with acc_see_whispers. A ranked user's chat goes out between two RoomUserNameChanged,
// the first with the rank's prefix. More than 5 messages lately (the room's chat protection, 2 by default) mutes for 30 seconds,
// longer each time; one message is forgotten a second. Typing shows to everyone.
// Talk and shouts are rooms.Chat sequences (hotel/rooms/sequences.hpp): the chat commands and the API's clients that intercept a
// line may claim it, and so may the room's wired, before the flood count; a user's lines keep their order while one waits.
// Whispers are said at once. Every line is logged once done (ChatSaid).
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

// rooms.Chat's own steps (Filtering, Checking, Flooding), and the rooms' housekeeping of their sequences and events: joined first.
void listen_chat(Hotel& h);

// Who said a line, where they said it: none (all null) once they are not in that room any more.
struct Speaker {
    Room* room = nullptr;
    RoomUnit* unit = nullptr;
    User* user = nullptr;
};
Speaker speaker_of(Hotel& h, const RoomChatLine& line);

// Arcturus's Habbo.mute: the user says nothing anywhere for seconds more (from now, when not muted), and is told how long, twice
// (FloodCounter, RemainingMute). Not for staff with acc_nomute. (Arcturus also sends the user's room IgnoreResult 2, which Nitro
// takes for "ignored": not here.)
void mute_user(User& u, int32_t seconds);

// The seconds of the user's mute left, 0 when they may talk (Arcturus's HabboStats.remainingMuteTime).
int32_t mute_left(const User& u);

// Every other room tick: one message of the user's flood count forgotten.
void forget_chat(User& user);

}  // namespace hotel
