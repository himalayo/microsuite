#include "hotel/login.hpp"

#include <string>
#include <utility>

#include "core/clock.hpp"
#include "core/sessions.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/navigator/composers.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/users/clothing.hpp"
#include "hotel/users/club.hpp"
#include "hotel/users/composers.hpp"

namespace hotel {

namespace {

// UserRemoving: every connection logged in as them, the current one and any older one still closing, is closed and unauthed, so
// nothing it still sends reaches a handler.
void log_out_removed(Hotel& h, const UserRemoving& e) {
    for (Connection& c : h.clients) {
        if (c.user != &e.user) continue;
        c.user = nullptr;
        c.authed = false;
        disconnect(c);
    }
    e.user.connection = nullptr;
}

void login_follows_rename(Hotel& h, const UserRenamed& e) {
    h.accounts.rename(e.old_name, e.user.username());
    h.sessions.rename_user(e.old_name, e.user.username());
}

}  // namespace

bool on_secure_login(Hotel& h, Connection& c, Reader& r) {
    if (c.authed) return true;
    const std::string_view ticket = r.str();
    if (!r.ok()) return false;
    const core::Session* s = h.sessions.find_by_token(ticket);
    if (!s) return false;
    User& u = *h.users.add(s->user);  // finds the existing user first
    bool refused = false;
    h.events.publish(h, LoginChecking{u, refused});
    if (refused) return false;  // closes this connection; an older one of the user's is left as it was
    // One connection per user: a new login replaces the old one. The old socket closes later; the user stays online through this one.
    if (Connection* old = connection_of(u)) disconnect(*old);
    h.events.publish(h, UserLoggingIn{u});  // the new client starts at the hotel view
    c.authed = true;
    c.session_id = s->id;
    c.user = &u;
    u.connection = &c;
    u.set_online(true);
    const int64_t now_s = core::now_us() / core::US_PER_S;

    // Arcturus's SecureLoginEvent, in its order. What the user's parts add to it (effects, clothes, club, favourites) are composed
    // from them; what other modules do at login is theirs, on UserLoggedIn.
    send(c, SecureLoginOKComposer{u.id});
    // The room to go to is the home room: so Arcturus's choice comes out with its data's retro.style.homeroom (on) and
    // hotel.home.room (none), a home room of 0 being none to go to.
    send(c, UserHomeRoomComposer{u.home_room(), u.home_room()});
    send(c, UserEffectsListComposer{u.inventory.effects.effects()});
    send_user_clothes(h, u);  // after a Redis round trip, unless the user owns no clothing
    send(c, NewUserIdentityComposer{});
    send(c, UserPermissionsComposer{u, now_s});
    send(c, AvailabilityStatusMessageComposer{});
    send(c, PingComposer{});
    send(c, EnableNotificationsComposer{});
    send(c, UserAchievementScoreComposer{u});
    send(c, IsFirstLoginOfDayComposer{});
    send(c, MysteryBoxKeysComposer{});
    send(c, BuildersClubExpiredComposer{});
    send(c, CfhTopicsComposer{});
    send(c, FavoriteRoomsCountComposer{u});
    send(c, GameCenterGameListComposer{});
    send(c, GameCenterAccountInfoComposer{3, 100});
    send(c, GameCenterAccountInfoComposer{0, 100});
    send_user_club(c, u, UserClubComposer::RESPONSE_LOGIN, now_s);
    // Arcturus sends ModTool here to staff with acc_supporttool: moderation does, first on UserLoggedIn.
    h.events.publish(h, UserLoggedIn{u});
    return true;
}

void release_user(Hotel& h, Connection& c) {
    User* u = std::exchange(c.user, nullptr);
    if (!u || u->connection != &c) return;  // replaced by a newer login, which keeps them online
    u->connection = nullptr;
    u->set_online(false);
    h.events.publish(h, UserLoggedOut{*u});
}

UserStore::Naming login_naming(Hotel& h) {
    return {
        .reserved = [&h](std::string_view name) { return h.accounts.find(name) != nullptr; },
        .may_rename =
            [&h](const User& u) {
                const core::Account* a = h.accounts.find(u.username());
                return a && a->ready && !a->configured;
            },
        .renamed = [&h](User& u, std::string_view old) { h.events.publish(h, UserRenamed{u, std::string(old)}); },
    };
}

void listen_login(Hotel& h) {
    h.events.listen<UserRemoving>(log_out_removed);
    h.events.listen<UserRenamed>(login_follows_rename);
}

void route_login(Router& router) {
    router.add(packets::in::SECURE_LOGIN, on_secure_login, Router::Needs::nothing);
    router.limit(packets::in::SECURE_LOGIN, 500);  // Arcturus's SecureLoginEvent.getRatelimit
}

void listen_ended_sessions(Hotel& h) {
    // Closed without a message: the protocol has no packet for this yet.
    h.sessions.add_end_listener([&h](uint32_t id, const char*) {
        for (Connection& c : h.clients)
            if (c.fd >= 0 && c.authed && !c.closing && c.session_id == id) disconnect(c);
    });
}

}  // namespace hotel
