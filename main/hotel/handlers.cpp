#include "hotel/handlers.hpp"

#include <string_view>

#include "core/sessions.hpp"
#include "hotel/composers.hpp"
#include "hotel/hotel.hpp"
#include "hotel/packets.hpp"

namespace hotel {

namespace {

// [str ticket], the session token from POST /api/login.
bool on_secure_login(core::Client& c, Reader& r) {
    if (c.authed) return true;
    const std::string_view ticket = r.str();
    if (!r.ok()) return false;
    const core::Session* s = core::g_sessions.find_by_token(ticket);
    if (!s) return false;
    c.authed = true;
    c.session_id = s->id;
    send(c, SecureLoginOKComposer{});
    return true;
}

}  // namespace

bool handle_packet(core::Client& c, uint16_t header, Reader& r) {
    switch (header) {
        case packets::in::SECURE_LOGIN:
            return on_secure_login(c, r);
        default:
            return true;    // unknown packets, and anything sent before login, are ignored
    }
}

}  // namespace hotel
