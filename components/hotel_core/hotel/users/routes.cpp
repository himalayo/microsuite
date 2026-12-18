#include "hotel/users/routes.hpp"

#include "core/clock.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users/furniture.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/activity.hpp"
#include "hotel/users/appearance.hpp"
#include "hotel/users/badges.hpp"
#include "hotel/users/camera.hpp"
#include "hotel/users/club.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/effects.hpp"
#include "hotel/users/ignoring.hpp"
#include "hotel/users/naming.hpp"
#include "hotel/users/profile.hpp"
#include "hotel/users/settings.hpp"
#include "hotel/users/talents.hpp"
#include "hotel/users/tour.hpp"
#include "hotel/users/wardrobe.hpp"

namespace hotel {

namespace {

namespace in = packets::in;

// InfoRetrieve: UserData, UserPerks and MeMenuSettings, as Arcturus's RequestUserDataEvent.
bool on_user_data(Hotel&, Connection& c, Reader&) {
    return send(c, UserDataComposer{*c.user}) && send(c, UserPerksComposer{*c.user}) && send(c, MeMenuSettingsComposer{*c.user});
}

bool on_user_credits(Hotel&, Connection& c, Reader&) { return send(c, UserCreditsComposer{*c.user}) && send(c, UserCurrencyComposer{*c.user}); }

bool on_user_club(Hotel&, Connection& c, Reader&) {
    return send_user_club(c, *c.user, UserClubComposer::RESPONSE_NORMAL, core::now_us() / core::US_PER_S);
}

bool on_request_achievements(Hotel& h, Connection& c, Reader&) {
    send_achievement_list(h, *c.user);  // after a Redis round trip
    return true;
}

// [int32 item][int32 view all]: Arcturus's RequestResolutionEvent, which answers the first view with NewYearResolutionComposer (66), a
// fixed sample of two achievements to resolve. Nitro's parser never makes its list, so it throws on any entry and the packet does
// nothing; an empty list it would read, and show a resolution Arcturus's never does. So nothing is sent, which Nitro sees the same.
bool on_resolution(Hotel&, Connection&, Reader& r) {
    r.i32();
    r.i32();
    return r.ok();
}

bool on_request_inventory_items(Hotel& h, Connection& c, Reader&) {
    send_inventory_items(h, *c.user);  // after a Redis round trip
    return true;
}

// One handler for each of the client's on/off settings, which share one.
template <uint16_t Header>
bool on_save_one_setting(Hotel&, Connection& c, Reader& r) {
    return on_save_setting(c, Header, r);
}

}  // namespace

void route_users(Router& router) {
    router.add(in::USER_DATA_REQUEST, on_user_data);
    router.add(in::REQUEST_CAMERA_CONFIGURATION, on_camera_configuration);
    router.add(in::RENDER_ROOM, on_camera_render);
    router.add(in::RENDER_ROOM_THUMBNAIL, on_camera_render);
    router.add(in::GET_TALENT_TRACK, on_talent_track);
    router.add(in::USER_ACTIVITY, on_user_activity);
    router.limit(in::USER_ACTIVITY, 250);  // Arcturus's UserActivityEvent.getRatelimit
    router.add(in::GET_USER_TAGS, on_get_user_tags);
    router.add(in::SET_HOME_ROOM, on_set_home_room);
    router.add(in::GET_TALENT_TRACK_LEVEL, on_talent_track_level);
    router.add(in::REQUEST_CREDITS, on_user_credits);
    router.add(in::REQUEST_USER_CLUB, on_user_club);
    router.add(in::REQUEST_ACHIEVEMENTS, on_request_achievements);
    router.add(in::ACHIEVEMENT_RESOLUTION, on_resolution);
    router.add(in::REQUEST_INVENTORY_ITEMS, on_request_inventory_items);
    router.limit(in::REQUEST_INVENTORY_ITEMS, 500);  // Arcturus's RequestInventoryItemsEvent.getRatelimit
    router.add(in::INVENTORY_OUTSIDE_ROOM, on_request_inventory_items);  // Arcturus answers both alike
    router.add(in::REQUEST_USER_WARDROBE, on_request_wardrobe);
    router.add(in::SAVE_WARDROBE, on_save_wardrobe);
    router.add(in::REQUEST_BADGES, on_request_badges);
    router.add(in::REQUEST_WEARING_BADGES, on_request_wearing_badges);
    router.add(in::WEAR_BADGES, on_wear_badges);
    router.limit(in::WEAR_BADGES, 250);  // Arcturus's UserWearBadgeEvent.getRatelimit
    router.add(in::SAVE_LOOK, on_save_look);
    router.add(in::SAVE_MOTTO, on_save_motto);
    router.add(in::CHECK_NAME, on_check_name);
    router.add(in::CHANGE_NAME, on_change_name);
    router.add(in::TOUR_PROCEED, on_tour_proceed);
    router.add(in::GET_USER_PROFILE, on_get_profile);
    router.add(in::IGNORE_USER, on_ignore_user);
    router.add(in::UNIGNORE_USER, on_unignore_user);
    router.add(in::GET_SOUND_SETTINGS, on_get_settings);
    router.add(in::SAVE_VOLUMES, on_save_volumes);
    router.add(in::SAVE_OLD_CHAT, on_save_one_setting<in::SAVE_OLD_CHAT>);
    router.add(in::SAVE_BLOCK_ROOM_INVITES, on_save_one_setting<in::SAVE_BLOCK_ROOM_INVITES>);
    router.add(in::SAVE_BLOCK_CAMERA_FOLLOW, on_save_one_setting<in::SAVE_BLOCK_CAMERA_FOLLOW>);
    router.add(in::SAVE_UI_FLAGS, on_save_ui_flags);
    router.add(in::SAVE_CHAT_BUBBLE, on_save_chat_bubble);
    router.add(in::ACTIVATE_EFFECT, on_activate_effect);
    router.add(in::ENABLE_EFFECT, on_enable_effect);
}

}  // namespace hotel
