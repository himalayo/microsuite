// Groups' packets, as Arcturus's guild events handle them (where they differ, it says why). Who may run a group: its owner, and
// staff with acc_guild_admin; who may let others in or out: its admins too.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;
class Router;

void route_groups(Router& router);
// What groups do as rooms and users change (hotel/groups/listeners.cpp): a group's rights in its room, its badges worn there, the
// groups on a profile, and a removed user's or room's groups.
void listen_groups(Hotel& h);

// [int32 group][bool new window]: GroupInformation.
bool on_group_information(Hotel& h, Connection& c, Reader& r);
// [int32 group][int32 page][str name filter][int32 level: 0 members, 1 admins, 2 requests]: GroupMembers.
bool on_group_members(Hotel& h, Connection& c, Reader& r);
// [int32 group]: in, or a request to be for an exclusive group; GroupInformation after.
bool on_group_join(Hotel& h, Connection& c, Reader& r);
// [int32 group][int32 user]: their request accepted, by an admin.
bool on_group_membership_accept(Hotel& h, Connection& c, Reader& r);
// [int32 group][int32 user]: their request turned down, by an admin or themselves.
bool on_group_membership_decline(Hotel& h, Connection& c, Reader& r);
// [int32 group][int32 user]: out of the group, by an admin or themselves; never its owner.
bool on_group_remove_member(Hotel& h, Connection& c, Reader& r);
// [int32 group][int32 user]: how much of their furniture the group's room holds, before they are removed.
bool on_group_confirm_remove_member(Hotel& h, Connection& c, Reader& r);
// [int32 group][int32 user]: a member made admin, or an admin a member, by the owner.
bool on_group_admin_give(Hotel& h, Connection& c, Reader& r);
bool on_group_admin_take(Hotel& h, Connection& c, Reader& r);
// [int32 group]: the badge one wears, or none.
bool on_group_favorite(Hotel& h, Connection& c, Reader& r);
bool on_group_unfavorite(Hotel& h, Connection& c, Reader& r);
// [str name][str description][int32 room][int32 colour][int32 colour][int32 n]([int32 part][int32 colour][int32 position])*:
// a group for one's room, for Habbo Club members, for GROUP_PRICE credits.
bool on_group_buy(Hotel& h, Connection& c, Reader& r);
// no body: GroupBuyData, the price and the rooms one may buy a group for.
bool on_group_buy_data(Hotel& h, Connection& c, Reader& r);
// [int32 group]: GroupSettings, for the editor.
bool on_group_settings(Hotel& h, Connection& c, Reader& r);
// [int32 group][str name][str description]
bool on_group_save_information(Hotel& h, Connection& c, Reader& r);
// [int32 group][int32 n]([int32 part][int32 colour][int32 position])*
bool on_group_save_badge(Hotel& h, Connection& c, Reader& r);
// [int32 group][int32 colour][int32 colour]
bool on_group_save_colors(Hotel& h, Connection& c, Reader& r);
// [int32 group][int32 state][int32 0 when members may decorate]
bool on_group_save_preferences(Hotel& h, Connection& c, Reader& r);
// [int32 group]: gone, by its owner.
bool on_group_delete(Hotel& h, Connection& c, Reader& r);
// no body: GroupParts, after a Redis round trip.
bool on_group_badge_parts(Hotel& h, Connection& c, Reader& r);
// no body: GuildMemberships, the groups one is in.
bool on_guild_memberships(Hotel& h, Connection& c, Reader& r);
// [int32 item][int32 group]: GroupFurniInfo, for an item of one's room.
bool on_group_furni_info(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
