#include "hotel/users/ignoring.hpp"

#include <algorithm>
#include <string_view>

#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

// The user called username in u's room, if u is in one.
User* in_same_room(Hotel& h, const User& u, std::string_view username) {
    if (!u.room) return nullptr;
    User* other = h.users.find_by_username(username);
    return other && other->room == u.room ? other : nullptr;
}

}  // namespace

bool on_ignore_user(Hotel& h, Connection& c, Reader& r) {
    const std::string_view name = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    User* target = in_same_room(h, u, name);
    if (!target || target == &u) return true;
    ignore_user(h, u, *target);
    return true;
}

void ignore_user(Hotel& h, User& u, User& target) {
    if (!u.ignores(target)) {
        u.ignored.push_back(target.id);
        u.mark_saved();
    }
    send_to(u, IgnoreResultComposer{IgnoreResultComposer::IGNORED, target.username()});
    h.events.publish(h, UserIgnored{u, target});
}

bool on_unignore_user(Hotel& h, Connection& c, Reader& r) {
    const std::string_view name = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    User* target = in_same_room(h, u, name);
    if (!target) return true;
    if (std::erase(u.ignored, target->id) > 0) u.mark_saved();
    send(c, IgnoreResultComposer{IgnoreResultComposer::UNIGNORED, target->username()});
    return true;
}

}  // namespace hotel
