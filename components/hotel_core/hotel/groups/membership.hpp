// Making groups, and who is in them. Each of these keeps a group, the User::groups of those in it and its room's Room::group in step,
// and tells the store (GroupStore::changed, which saves it). They send nothing: what the clients are told is the handlers'
// (hotel/groups/handlers.cpp).
#pragma once

#include <cstdint>
#include <string_view>

#include "hotel/groups/group.hpp"

namespace hotel {

struct Hotel;
struct Room;
struct User;

// A new group for the owner's room, which has none, the owner in it (Arcturus's createGuild). Its rights are the caller's to take
// (remove_all_rights): in a group's room they come from the group.
Group& create_group(Hotel& h, User& owner, Room& room, std::string_view name, std::string_view description, std::string badge,
                    int32_t colour_one, int32_t colour_two);
// The group gone: nobody in it, nor wearing its badge, and its room without one (Arcturus's deleteGuild).
void delete_group(Hotel& h, Group& g);

// The user in the group with that rank: a new entry, or their entry's rank changed (an accepted request, an admin made or unmade).
// A new member joins now. The owner keeps their rank.
void set_member(Hotel& h, Group& g, int32_t user_id, GroupRank rank, int64_t now_s);
// The user out of the group, or their request to join gone, and its badge off them if they wore it. Not the owner.
void remove_member(Hotel& h, Group& g, int32_t user_id);
// The group whose badge the user wears: one they are in, or none.
void set_favourite(Hotel& h, User& u, const Group* g);

// A group just loaded (hotel/groups/record.hpp): its room's Room::group and its members' User::groups, for those still there.
void link_group(Hotel& h, Group& g);

// The users whose rights in a group's room come from it: its room's level for them (Arcturus's getGuildRightLevel), one of
// hotel/rooms/rights.hpp's levels.
int32_t group_rights_level(const Group& g, int32_t user_id);

}  // namespace hotel
