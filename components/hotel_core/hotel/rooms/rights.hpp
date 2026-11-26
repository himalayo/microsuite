// Room rights, kicks, bans, mutes and the doorbell, as Arcturus's Room and RoomManager:
//   rights: the owner gives them to someone in the room or a friend, and takes them (one, all, or one's own); a user's level shows
//     as their flatctrl status: 5 for owners (Arcturus's MODERATOR), 1 with rights, 0 without.
//   kick: those with rights walk someone to the door, and out; ban: for an hour, a day or for good, out of the room at once;
//     mute: a user for some minutes, or the whole room for those without rights. Mutes are not saved, as Arcturus.
//   doorbell: someone entering a locked room rings for those with rights in it, who let them in or turn them away.
#pragma once

#include <cstdint>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

constexpr int32_t RIGHTS_NONE = 0;
constexpr int32_t RIGHTS_RIGHTS = 1;        // Arcturus's RoomRightLevels.RIGHTS
constexpr int32_t RIGHTS_GROUP_RIGHTS = 2;  // GUILD_RIGHTS: a member of the room's group, which lets its members decorate
constexpr int32_t RIGHTS_GROUP_ADMIN = 3;   // GUILD_ADMIN: an admin of the room's group
constexpr int32_t RIGHTS_MODERATOR = 5;     // and MODERATOR, which owners get

// Arcturus's refreshRightsForHabbo: RoomOwner for owners, then their level, and the rights list for owners. Sets the level on the
// user's unit when they have one, for the next tick's status. The level. Others' level is RIGHTS with rights, and RightsFiguring's
// listeners may change it (a group's room: hotel/groups/).
int32_t send_rights(Hotel& h, User& u, Room& room);

// Arcturus's Room.ejectUserFurni: the user's furniture in the room back to their inventory, which tells them when online (with none,
// an empty AddHabboItem). It only tells them so far: their furniture stays where it is.
void eject_user_furni(Hotel& h, int32_t user_id);

// Arcturus's Room.kickHabbo: told (when told) that they are kicked, then walked to the door, which takes them out; at once when
// there is no way there or they stand next to it.
void kick_from_room(Hotel& h, Room& room, User& target, bool told);

// Arcturus's Room.removeAllRights: each one's furniture back to them, the rights gone, and the level of everyone in the room sent
// again.
void remove_all_rights(Hotel& h, Room& room);

// Whether the user is banned from the room, as Arcturus's isBanned: a ban that has run out is lifted, which tells the room.
bool is_banned(Room& room, const User& u, int64_t now_s);

// Whether what the user says in the room is dropped (Arcturus's talk checks): the room muted and the user without rights, or the
// user muted there; for the latter MutedWhisper tells them for how long.
bool muted_in_room(Room& room, User& u, int64_t now_s);

// [int32 user]
bool on_give_rights(Hotel& h, Connection& c, Reader& r);
// [int32 n][int32 user]*
bool on_take_rights(Hotel& h, Connection& c, Reader& r);
// [int32 room]: one's own rights
bool on_take_own_rights(Hotel& h, Connection& c, Reader& r);
// [int32 room]
bool on_take_all_rights(Hotel& h, Connection& c, Reader& r);
// no body: the list of who has rights, for the owner
bool on_rights_list(Hotel& h, Connection& c, Reader& r);
// [int32 user]
bool on_kick(Hotel& h, Connection& c, Reader& r);
// [int32 user][int32 room][str RWUAM_BAN_USER_HOUR | _DAY | _PERM]
bool on_ban(Hotel& h, Connection& c, Reader& r);
// [int32 user][int32 room]
bool on_unban(Hotel& h, Connection& c, Reader& r);
// [int32 room]
bool on_ban_list(Hotel& h, Connection& c, Reader& r);
// [int32 user][int32 room][int32 minutes]
bool on_mute_user(Hotel& h, Connection& c, Reader& r);
// no body: the owner mutes or unmutes the room
bool on_room_mute(Hotel& h, Connection& c, Reader& r);
// [str name][bool let in]
bool on_doorbell(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
