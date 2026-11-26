#include "hotel/groups/handlers.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"

namespace hotel {

namespace {

// GetHabboGroupBadges: Arcturus's handler does nothing (a room's badges come with entering it).
bool on_get_habbo_group_badges(Hotel&, Connection&, Reader&) { return true; }

}  // namespace

void route_groups(Router& router) {
    namespace in = packets::in;
    router.add(in::GROUP_INFORMATION, on_group_information);
    router.add(in::GROUP_MEMBERS, on_group_members);
    router.add(in::GROUP_JOIN, on_group_join);
    router.add(in::GROUP_MEMBERSHIP_ACCEPT, on_group_membership_accept);
    router.add(in::GROUP_MEMBERSHIP_DECLINE, on_group_membership_decline);
    router.add(in::GROUP_REMOVE_MEMBER, on_group_remove_member);
    router.add(in::GROUP_CONFIRM_REMOVE_MEMBER, on_group_confirm_remove_member);
    router.add(in::GROUP_ADMIN_GIVE, on_group_admin_give);
    router.add(in::GROUP_ADMIN_TAKE, on_group_admin_take);
    router.add(in::GROUP_FAVORITE, on_group_favorite);
    router.add(in::GROUP_UNFAVORITE, on_group_unfavorite);
    router.add(in::GROUP_BUY, on_group_buy);
    router.add(in::GROUP_BUY_DATA, on_group_buy_data);
    router.add(in::GROUP_SETTINGS, on_group_settings);
    router.add(in::GROUP_SAVE_INFORMATION, on_group_save_information);
    router.add(in::GROUP_SAVE_BADGE, on_group_save_badge);
    router.add(in::GROUP_SAVE_COLORS, on_group_save_colors);
    router.add(in::GROUP_SAVE_PREFERENCES, on_group_save_preferences);
    router.add(in::GROUP_DELETE, on_group_delete);
    router.add(in::GROUP_BADGE_PARTS, on_group_badge_parts);
    router.add(in::GUILD_MEMBERSHIPS, on_guild_memberships);
    router.add(in::GROUP_FURNI_INFO, on_group_furni_info);
    router.add(in::GET_HABBO_GROUP_BADGES, on_get_habbo_group_badges);
}

}  // namespace hotel
