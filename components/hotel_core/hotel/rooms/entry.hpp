// Entering and leaving rooms, as Arcturus's RoomManager does it, in its two steps:
//   RoomEnter (2312): access checks; the user's door place; the room's model fetched from Redis unless a room already holds it;
//     then RoomOpen, RoomReady (the model name), paints, rights, score and event. The user is now loading the room.
//   FurnitureAliases (3898) or GetRoomEntryData (2300), whichever Nitro sends after RoomReady (Arcturus takes both): the maps, the
//     user into the room, everyone in it, the room's data, and its (no) items.
// Rights, bans and the doorbell are hotel/rooms/rights.hpp's. Not yet: bots, pets, furniture.
#pragma once

#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

// [int32 room id][int32][int32]: RoomData, telling Nitro to enter unless the ints are 0 and 1 (Arcturus's RequestRoomDataEvent).
bool on_get_guest_room(Hotel& h, Connection& c, Reader& r);
// [int32 room id][str password]
bool on_room_enter(Hotel& h, Connection& c, Reader& r);
// FurnitureAliases and GetRoomEntryData: no body.
bool on_room_entry_data(Hotel& h, Connection& c, Reader& r);
bool on_furniture_aliases(Hotel& h, Connection& c, Reader& r);
// DesktopView: back to the hotel view, out of any room.
bool on_hotel_view(Hotel& h, Connection& c, Reader& r);

// Takes the user out of their room, telling the others; HotelView to them too when to_hotel_view. Also stops any room they were
// loading. For a user going offline, a new login, and a room being deleted.
// hosted: as Arcturus's leaveRoom, which tells VisitorLeft (hotel/events.hpp); false for its removeHabbo (entering another
// room, a ban) and a user being removed.
void leave_room(Hotel& h, User& user, bool to_hotel_view, bool hosted = true);

// UserRemoving: out of their room, the others told, and out of any room they were entering.
void rooms_on_user_removing(Hotel& h, const UserRemoving& e);
// UserRenamed: the user's rooms and bans show the new name, and their room is told it (RoomUserNameChanged).
void rooms_on_user_renamed(Hotel& h, const UserRenamed& e);

// Everyone out (to the hotel view), as Arcturus's ejectAll, before the room is deleted.
void eject_all(Hotel& h, Room& room);

// Owner of the room: its owner, or acc_anyroomowner (Arcturus's isOwner).
bool is_room_owner(const Room& room, const User& user);

// Rights in the room, as Arcturus's hasRights: the owner, those given rights, and anyone in the room whose unit has a level.
bool has_rights(const Room& room, const User& user);

// Arcturus's loadRoomsForHabbo, at login: the user's rooms become active (Room::active); and unloadRoomsForHabbo, when they go
// offline: those of theirs with nobody in them no longer are.
void load_rooms_of(Hotel& h, const User& user);
// Going offline after a ban took the user out of a room (User::removed_from): Arcturus's leaveRoom of it, which tells the room again.
void leave_banned_room(Hotel& h, User& u);
void unload_rooms_of(Hotel& h, const User& user);
// Arcturus's clearInactiveRooms, every INACTIVE_ROOMS_EVERY_S: active rooms never entered whose owner is offline no longer are.
void clear_inactive_rooms(Hotel& h);
constexpr int64_t INACTIVE_ROOMS_EVERY_S = 120;  // its CleanerThread.REMOVE_INACTIVE_ROOMS

// Arcturus's enterRoom with overrideChecks, for one let in at the doorbell: only a ban keeps them out.
void enter_room_past_checks(Hotel& h, User& user, Room& room);

// To everyone in the room, composed once (SharedPacket).
void send_room(Room& room, const Composer& p);

// Where the user on c is, with their unit; both null when not in a room (or not logged in).
struct InRoom {
    Room* room = nullptr;
    RoomUnit* unit = nullptr;
};
InRoom in_room(Connection& c);

}  // namespace hotel
