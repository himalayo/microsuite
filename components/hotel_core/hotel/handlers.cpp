#include "hotel/handlers.hpp"

#include <string_view>

#include "core/sessions.hpp"
#include "hotel/clothing.hpp"
#include "hotel/composers.hpp"
#include "hotel/hotel.hpp"
#include "hotel/packets.hpp"
#include "hotel/users.hpp"

namespace hotel {

namespace {

// [str ticket], the session token from POST /api/login.
bool on_secure_login(Connection& c, Reader& r) {
    if (c.authed) return true;
    const std::string_view ticket = r.str();
    if (!r.ok()) return false;
    const core::Session* s = core::g_sessions.find_by_token(ticket);
    if (!s) return false;
    User* usr = hotel::g_users.add(s->user);  // finds the existing user first
    if (!usr) return false;                   // user list full
    // One connection per user: a new login replaces the old one. The old socket closes later; the user stays online through this one.
    if (Connection* old = connection_of(*usr)) disconnect(*old);
    c.authed = true;
    c.session_id = s->id;
    c.user = usr;
    usr->online = true;

    send(c, SecureLoginOKComposer{});
    send(c, UserHomeRoomComposer{usr->home_room, 0});
    send(c, UserEffectsListComposer{usr->inventory.effects.effects()});
    send_user_clothes(*usr);  // after a Redis round trip, unless the user owns no clothing
    send(c, NewUserIdentityComposer{});
    send(c, UserPermissionsComposer{*usr});
    send(c, AvailabilityStatusMessageComposer{});
    send(c, PingComposer{});
    return true;
}

bool on_user_data(Connection& c) {
    if (!c.authed) return true;
    return send(c, UserDataComposer{*c.user});
}

}  // namespace

bool handle_packet(Connection& c, uint16_t header, Reader& r) {
    switch (header) {
        case packets::in::SECURE_LOGIN:
            return on_secure_login(c, r);
        case packets::in::USER_DATA_REQUEST:
            return on_user_data(c);
        default:
            return true;  // unknown packets, and anything sent before login, are ignored
    }
}

}  // namespace hotel
