// Entering and leaving rooms, as Arcturus's RoomManager does it, in its two steps:
//   RoomEnter (2312): access checks; the user's door place; the room's model fetched from Redis unless a room already holds it;
//     then RoomOpen, RoomReady (the model name), paints, rights, score and event. The user is now loading the room.
//   FurnitureAliases (3898) or GetRoomEntryData (2300), whichever Nitro sends after RoomReady (Arcturus takes both): the maps, the
//     user into the room, everyone in it, the room's data, and its (no) items.
// Not yet: doorbells (a locked room is closed to all but its owner and acc_enteranyroom), bans, queues, bots, pets, furniture.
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
bool on_room_entry_data(Hotel& h, Connection& c);
// DesktopView: back to the hotel view, out of any room.
bool on_hotel_view(Hotel& h, Connection& c);

// Takes the user out of their room, telling the others; HotelView to them too when to_hotel_view. Also stops any room they were
// loading. For a user going offline, a new login, and a room being deleted.
void leave_room(Hotel& h, User& user, bool to_hotel_view);

// UserRemoving: out of their room, the others told, and out of any room they were entering.
void rooms_on_user_removing(Hotel& h, const UserRemoving& e);

// Everyone out (to the hotel view), as Arcturus's ejectAll, before the room is deleted.
void eject_all(Hotel& h, Room& room);

// Owner of the room: its owner, or acc_anyroomowner (Arcturus's isOwner).
bool is_room_owner(const Room& room, const User& user);

// Rights in the room, as Arcturus's hasRights: there are no rights lists yet, so the owner.
bool has_rights(const Room& room, const User& user);

// To everyone in the room.
void send_room(Room& room, const Composer& p);
// To the user, when online.
void send_to(User& user, const Composer& p);

// Where the user on c is, with their unit; both null when not in a room (or not logged in).
struct InRoom {
    Room* room = nullptr;
    RoomUnit* unit = nullptr;
};
InRoom in_room(Connection& c);

}  // namespace hotel
