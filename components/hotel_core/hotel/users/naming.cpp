#include "hotel/users/naming.hpp"

#include <string>
#include <string_view>
#include <vector>

#include "core/accounts.hpp"
#include "hotel/common/random.hpp"
#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using Result = NameCheckResultComposer::Result;

// Four free names: the name and a number below 10000, as Arcturus's (whose may be taken).
std::vector<std::string> suggestions_for(const UserStore& users, std::string_view name) {
    std::vector<std::string> out;
    for (int tries = 0; out.size() < 4 && tries < 40; tries++) {
        std::string s = std::string(name) + std::to_string(random_below(10000));
        if (users.name_available(s) && std::ranges::find(out, s) == out.end()) out.push_back(std::move(s));
    }
    return out;
}

// Arcturus's checks: the length, then whether it is taken, then its characters; the store (UserStore::name_available) decides what
// is taken. An invalid name can be nobody's, so it is not valid rather than taken.
Result check(const UserStore& users, const User& u, std::string_view name) {
    const size_t n = text::chars(name);
    if (n < core::USERNAME_MIN) return Result::TOO_SHORT;
    if (n > core::USERNAME_MAX) return Result::TOO_LONG;
    if (text::iequals(name, u.username())) return Result::TAKEN;
    if (!core::valid_username(name)) return Result::NOT_VALID;
    if (!users.name_available(name, &u)) return Result::TAKEN;
    return Result::AVAILABLE;
}

// The change is over: the user may not change their name again.
void end_change(Connection& c, User& u) {
    u.set_allow_name_change(false);
    send(c, NameChangedComposer{u.username()});
    send(c, UserDataComposer{u});
}

}  // namespace

bool on_check_name(Hotel& h, Connection& c, Reader& r) {
    const std::string_view name = r.str();
    if (!r.ok()) return false;
    if (!c.user->allow_name_change()) return true;
    User& u = *c.user;
    Result result = check(h.users, u, name);
    // Free, but the user may not be renamed (their login could not follow them): taken, as far as they can tell.
    if (result == Result::AVAILABLE && !h.users.may_rename(u)) result = Result::TAKEN;
    if (result == Result::AVAILABLE) u.name_checked = std::string(name);
    return send(c, NameCheckResultComposer{result, name, result == Result::TAKEN ? suggestions_for(h.users, name)
                                                                                 : std::vector<std::string>{}});
}

bool on_change_name(Hotel& h, Connection& c, Reader& r) {
    const std::string_view name = r.str();
    if (!r.ok()) return false;
    if (!c.user->allow_name_change()) return true;
    User& u = *c.user;
    if (text::iequals(name, u.username())) {  // keeping it: Arcturus tells the user's own client of the name, as at a change
        send(c, RoomUserNameChangedComposer{u.id, u.room && u.room->unit_of(u) ? u.room->unit_of(u)->id : 0, u.username()});
        end_change(c, u);
        return true;
    }
    if (name.empty() || name != u.name_checked) return true;
    switch (h.users.rename(u, name)) {
        case UserStore::Renamed::ok:
            u.name_checked.clear();
            end_change(c, u);
            break;
        case UserStore::Renamed::taken:
            send(c, NameCheckResultComposer{Result::TAKEN, name});
            break;
        case UserStore::Renamed::not_allowed:
        case UserStore::Renamed::invalid:
            break;  // checked already: cannot happen
    }
    return true;
}

}  // namespace hotel
