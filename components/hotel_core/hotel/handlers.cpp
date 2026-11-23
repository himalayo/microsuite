#include "hotel/handlers.hpp"

#include <algorithm>
#include <string_view>

#include "core/clock.hpp"
#include "core/sessions.hpp"
#include "hotel/catalog/pages.hpp"
#include "hotel/catalog/purchase.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/inventory/furniture.hpp"
#include "hotel/messenger/composers.hpp"
#include "hotel/messenger/friend_graph.hpp"
#include "hotel/messenger/friends.hpp"
#include "hotel/navigator/composers.hpp"
#include "hotel/navigator/navigator.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/clothing.hpp"
#include "hotel/users/club.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

// [str ticket], the session token from POST /api/login.
bool on_secure_login(Hotel& h, Connection& c, Reader& r) {
    if (c.authed) return true;
    const std::string_view ticket = r.str();
    if (!r.ok()) return false;
    const core::Session* s = core::g_sessions.find_by_token(ticket);
    if (!s) return false;
    User* usr = h.users.add(s->user);  // finds the existing user first
    // One connection per user: a new login replaces the old one. The old socket closes later; the user stays online through this one.
    if (Connection* old = connection_of(*usr)) disconnect(*old);
    leave_room(h, *usr, false);  // the new client starts at the hotel view
    c.authed = true;
    c.session_id = s->id;
    c.user = usr;
    usr->connection = &c;
    usr->set_online(true);
    const int64_t now_s = core::now_us() / core::US_PER_S;

    send(c, SecureLoginOKComposer{});
    send(c, UserHomeRoomComposer{usr->home_room(), 0});
    send(c, UserEffectsListComposer{usr->inventory.effects.effects()});
    send_user_clothes(h, *usr);  // after a Redis round trip, unless the user owns no clothing
    send(c, NewUserIdentityComposer{});
    send(c, UserPermissionsComposer{*usr, now_s});
    send(c, AvailabilityStatusMessageComposer{});
    send(c, PingComposer{});
    send(c, EnableNotificationsComposer{});
    send(c, UserAchievementScoreComposer{*usr});
    send(c, IsFirstLoginOfDayComposer{});
    send(c, MysteryBoxKeysComposer{});
    send(c, BuildersClubExpiredComposer{});
    send(c, CfhTopicsComposer{});
    send(c, FavoriteRoomsCountComposer{*usr});
    send(c, GameCenterGameListComposer{});
    send(c, GameCenterAccountInfoComposer{3, 100});
    send(c, GameCenterAccountInfoComposer{0, 100});
    send_user_club(c, *usr, UserClubComposer::RESPONSE_LOGIN, now_s);
    // Arcturus also sends ModTool here to staff with acc_supporttool. There is no mod tool yet, and no rank has that permission.
    send_inventory_achievements(h, *usr);  // after a Redis round trip
    // Arcturus adds the navigator's default searches to a user once and sends them then; later logins get them when the navigator
    // asks. Users last until reboot here.
    if (!usr->got_default_saved_searches) {
        usr->got_default_saved_searches = true;
        for (const char* code : DEFAULT_SAVED_SEARCHES)
            usr->saved_searches.push_back({int32_t(usr->saved_searches.size()) + 1, code, ""});
        send(c, NavigatorSavedSearchesComposer{usr->saved_searches});
    }
    return true;
}

bool on_user_data(Connection& c) {
    if (!c.authed) return true;
    return send(c, UserDataComposer{*c.user});
}

bool on_user_credits(Connection& c)
{
    if (!c.authed) return true;
    bool out = send(c, UserCreditsComposer{*c.user});
    if (out) out = send(c, UserCurrencyComposer{*c.user});
    return out;
}

// RequestInitFriends: MessengerInit, then the friend list in pages, at least one, as Arcturus's RequestInitFriendsEvent.
bool on_friends_init(Hotel& h, Connection& c) {
    if (!c.authed) return true;
    if (!send(c, MessengerInitComposer{*c.user})) return false;
    const size_t count = h.friends.friend_count(c.user->id);
    const int32_t pages = int32_t((count + FRIENDS_PER_PAGE - 1) / FRIENDS_PER_PAGE);  // 0 with no friends, as Arcturus
    for (int32_t page = 0; page < std::max<int32_t>(pages, 1); page++)
        if (!send(c, FriendsComposer{h.friends, *c.user, pages, page})) return false;
    return true;
}

}  // namespace

bool handle_packet(Hotel& h, Connection& c, uint16_t header, Reader& r) {
    switch (header) {
        case packets::in::SECURE_LOGIN:
            return on_secure_login(h, c, r);
        case packets::in::USER_DATA_REQUEST:
            return on_user_data(c);
        case packets::in::REQUEST_ACHIEVEMENTS:
            if (c.authed) send_achievement_list(h, *c.user);  // after a Redis round trip
            return true;
        case packets::in::REQUEST_CREDITS:
            return on_user_credits(c);
        case packets::in::REQUEST_FRIENDS_INIT:
            return on_friends_init(h, c);
        case packets::in::FRIEND_REQUESTS:
            return !c.authed || send(c, LoadFriendRequestsComposer{h.friends, *c.user});
        case packets::in::ACCEPT_FRIEND_REQUESTS:
            return on_accept_friend_requests(h, c, r);
        case packets::in::DECLINE_FRIEND_REQUESTS:
            return on_decline_friend_requests(h, c, r);
        case packets::in::REQUEST_FRIEND:
            return on_request_friend(h, c, r);
        case packets::in::REMOVE_FRIENDS:
            return on_remove_friends(h, c, r);
        case packets::in::CHANGE_RELATION:
            return on_change_relation(h, c, r);
        case packets::in::SEARCH_USER:
            return on_search_user(h, c, r);
        case packets::in::FRIEND_PRIVATE_MESSAGE:
            return on_friend_private_message(h, c, r);
        case packets::in::REQUEST_USER_CLUB:
            if (!c.authed) return true;
            return send_user_club(c, *c.user, UserClubComposer::RESPONSE_NORMAL, core::now_us() / core::US_PER_S);
        case packets::in::REQUEST_NAVIGATOR_INIT:
            return on_navigator_init(c);
        case packets::in::NAVIGATOR_SETTINGS_SAVE:
            return on_navigator_settings_save(c, r);
        case packets::in::NAVIGATOR_LIST_COLLAPSE:
            return on_navigator_list_collapse(c, r, true);
        case packets::in::NAVIGATOR_LIST_OPEN:
            return on_navigator_list_collapse(c, r, false);
        case packets::in::NAVIGATOR_LIST_MODE:
            return on_navigator_list_mode(c, r);
        case packets::in::NAVIGATOR_SAVED_SEARCH_ADD:
            return on_saved_search_add(c, r);
        case packets::in::NAVIGATOR_SAVED_SEARCH_DELETE:
            return on_saved_search_delete(c, r);
        case packets::in::GET_USER_FLAT_CATS:
            return on_room_categories(h, c);
        case packets::in::GET_USER_EVENT_CATS:
            return on_event_categories(c);
        case packets::in::NAVIGATOR_SEARCH:
            return on_navigator_search(h, c, r);
        case packets::in::CAN_CREATE_ROOM:
            return on_can_create_room(h, c);
        case packets::in::CREATE_ROOM:
            return on_create_room(h, c, r);
        case packets::in::DELETE_ROOM:
            return on_delete_room(h, c, r);
        case packets::in::GET_GUEST_ROOM:
            return on_get_guest_room(h, c, r);
        case packets::in::ROOM_ENTER:
            return on_room_enter(h, c, r);
        case packets::in::FURNITURE_ALIASES:
        case packets::in::ROOM_ENTRY_DATA:
            return on_room_entry_data(h, c);
        case packets::in::HOTEL_VIEW:
            return on_hotel_view(h, c);
        case packets::in::WALK:
            return on_walk(c, r);
        case packets::in::TALK:
            return on_talk(c, r);
        case packets::in::SHOUT:
            return on_shout(c, r);
        case packets::in::WHISPER:
            return on_whisper(c, r);
        case packets::in::START_TYPING:
            return on_typing(c, true);
        case packets::in::STOP_TYPING:
            return on_typing(c, false);
        case packets::in::DANCE:
            return on_dance(c, r);
        case packets::in::ACTION:
            return on_action(c, r);
        case packets::in::SIGN:
            return on_sign(c, r);
        case packets::in::SIT:
            return on_sit(c);
        case packets::in::LOOK_AT:
            return on_look_at(c, r);
        case packets::in::REQUEST_INVENTORY_ITEMS:
            if (c.authed) send_inventory_items(h, *c.user);  // after a Redis round trip
            return true;
        case packets::in::REQUEST_CATALOG_MODE:
            return on_catalog_mode(h, c, r);
        case packets::in::REQUEST_CATALOG_PAGE:
            return on_catalog_page(h, c, r);
        case packets::in::CATALOG_BUY_ITEM:
            return on_catalog_buy(h, c, r);
        case packets::in::REQUEST_DISCOUNT:
            return on_discount(c);
        case packets::in::REQUEST_GIFT_CONFIGURATION:
            return on_gift_configuration(h, c);
        default:
            return true;  // unknown packets, and anything sent before login, are ignored
    }
}

}  // namespace hotel
