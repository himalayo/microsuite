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
    router.limit(in::GROUP_INFORMATION, 500);  // Arcturus's RequestGuildInfoEvent.getRatelimit
    router.add(in::GROUP_MEMBERS, on_group_members);
    router.limit(in::GROUP_MEMBERS, 500);  // Arcturus's RequestGuildMembersEvent.getRatelimit
    router.add(in::GROUP_JOIN, on_group_join);
    router.limit(in::GROUP_JOIN, 500);  // Arcturus's RequestGuildJoinEvent.getRatelimit
    router.add(in::GROUP_MEMBERSHIP_ACCEPT, on_group_membership_accept);
    router.limit(in::GROUP_MEMBERSHIP_ACCEPT, 500);  // Arcturus's GuildAcceptMembershipEvent.getRatelimit
    router.add(in::GROUP_MEMBERSHIP_DECLINE, on_group_membership_decline);
    router.limit(in::GROUP_MEMBERSHIP_DECLINE, 500);  // Arcturus's GuildDeclineMembershipEvent.getRatelimit
    router.add(in::GROUP_REMOVE_MEMBER, on_group_remove_member);
    router.limit(in::GROUP_REMOVE_MEMBER, 500);  // Arcturus's GuildRemoveMemberEvent.getRatelimit
    router.add(in::GROUP_CONFIRM_REMOVE_MEMBER, on_group_confirm_remove_member);
    router.limit(in::GROUP_CONFIRM_REMOVE_MEMBER, 500);  // Arcturus's GuildConfirmRemoveMemberEvent.getRatelimit
    router.add(in::GROUP_ADMIN_GIVE, on_group_admin_give);
    router.limit(in::GROUP_ADMIN_GIVE, 500);  // Arcturus's GuildSetAdminEvent.getRatelimit
    router.add(in::GROUP_ADMIN_TAKE, on_group_admin_take);
    router.limit(in::GROUP_ADMIN_TAKE, 500);  // Arcturus's GuildRemoveAdminEvent.getRatelimit
    router.add(in::GROUP_FAVORITE, on_group_favorite);
    router.limit(in::GROUP_FAVORITE, 500);  // Arcturus's GuildSetFavoriteEvent.getRatelimit
    router.add(in::GROUP_UNFAVORITE, on_group_unfavorite);
    router.limit(in::GROUP_UNFAVORITE, 500);  // Arcturus's GuildRemoveFavoriteEvent.getRatelimit
    router.add(in::GROUP_BUY, on_group_buy);
    router.limit(in::GROUP_BUY, 500);  // Arcturus's RequestGuildBuyEvent.getRatelimit
    router.add(in::GROUP_BUY_DATA, on_group_buy_data);
    router.add(in::GROUP_SETTINGS, on_group_settings);
    router.limit(in::GROUP_SETTINGS, 500);  // Arcturus's RequestGuildManageEvent.getRatelimit
    router.add(in::GROUP_SAVE_INFORMATION, on_group_save_information);
    router.limit(in::GROUP_SAVE_INFORMATION, 500);  // Arcturus's GuildChangeNameDescEvent.getRatelimit
    router.add(in::GROUP_SAVE_BADGE, on_group_save_badge);
    router.limit(in::GROUP_SAVE_BADGE, 500);  // Arcturus's GuildChangeBadgeEvent.getRatelimit
    router.add(in::GROUP_SAVE_COLORS, on_group_save_colors);
    router.limit(in::GROUP_SAVE_COLORS, 500);  // Arcturus's GuildChangeColorsEvent.getRatelimit
    router.add(in::GROUP_SAVE_PREFERENCES, on_group_save_preferences);
    router.limit(in::GROUP_SAVE_PREFERENCES, 500);  // Arcturus's GuildChangeSettingsEvent.getRatelimit
    router.add(in::GROUP_DELETE, on_group_delete);
    router.limit(in::GROUP_DELETE, 500);  // Arcturus's GuildDeleteEvent.getRatelimit
    router.add(in::GROUP_BADGE_PARTS, on_group_badge_parts);
    router.add(in::GUILD_MEMBERSHIPS, on_guild_memberships);
    router.limit(in::GUILD_MEMBERSHIPS, 500);  // Arcturus's RequestOwnGuildsEvent.getRatelimit
    router.add(in::GROUP_FURNI_INFO, on_group_furni_info);
    router.limit(in::GROUP_FURNI_INFO, 500);  // Arcturus's RequestGuildFurniWidgetEvent.getRatelimit
    router.add(in::GET_HABBO_GROUP_BADGES, on_get_habbo_group_badges);
}

}  // namespace hotel
