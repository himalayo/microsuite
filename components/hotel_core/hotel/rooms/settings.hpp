// A room's settings as its owner edits them (Arcturus's RequestRoomSettingsEvent and RoomSettingsSaveEvent), the room's own word
// filter, and liking a room (RoomManager.voteForRoom).
#pragma once

#include <string>

namespace hotel {

struct Hotel;
struct Connection;
struct Room;
struct User;
class Reader;
class Router;

// Whether the user may still like the room: not their own, and not liked yet.
bool may_vote(const Room& room, const User& user);

// [int32 room]: RoomSettingsData, the settings of that room, while it is loaded, to anyone who asks (as Arcturus).
bool on_room_settings(Hotel& h, Connection& c, Reader& r);

// [int32 room][str name][str description][int32 door][str password][int32 max users][int32 category][int32 count][str tag]...
// [int32 trade][bool pets][bool pets eat][bool walk through][bool hide walls][int32 wall][int32 floor][int32 mute][int32 kick]
// [int32 ban][int32 chat mode][int32 chat weight][int32 chat speed][int32 chat distance][int32 flood protection]: the owner's new
// settings, after Arcturus's checks (RoomSettingsError for a name missing or too long, a password needed, a tag too long or one of
// the staff's). The room is told (thickness, chat settings, RoomSettingsUpdated), the owner that they were saved. A category the
// owner may not use is left as it was.
bool on_save_room_settings(Hotel& h, Connection& c, Reader& r);

// [int32 room]: RoomFilterSettings, the room's own filtered words, to one with rights there (SelfModRoomFilterSeen).
bool on_room_filter_words(Hotel& h, Connection& c, Reader& r);

// [int32 room][bool add][str word]: the owner, in the room, adds a word to its filter or takes one off. A word over 25 characters
// is cut to 24, as Arcturus cuts it.
bool on_modify_room_filter(Hotel& h, Connection& c, Reader& r);

// [int32 vote]: the user likes the room they are in, once (RoomScore to everyone there, with whether each may still like it).
bool on_room_vote(Hotel& h, Connection& c, Reader& r);

// The words of the room's filter in message, each "bobba", ignoring case (Room.talk's replaceAll), unless the speaker's rank is
// above filtering (acc_chat_no_filter).
void filter_room_chat(const Room& room, const User& speaker, std::string& message);

void route_room_settings(Router& router);

}  // namespace hotel
