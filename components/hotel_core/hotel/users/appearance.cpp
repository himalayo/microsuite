#include "hotel/users/appearance.hpp"

#include <string>
#include <string_view>

#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

bool on_save_look(Hotel& h, Connection& c, Reader& r) {
    const std::string gender(r.str());
    const std::string look(r.str());
    if (!r.ok()) return false;
    if ((gender != "M" && gender != "F") || look.size() > MAX_LOOK) return true;
    User& u = *c.user;
    u.set_look(look);
    u.set_gender(gender);
    send(c, UpdateLookComposer{u});
    h.events.publish(h, LookSaved{u});  // the room shows them (hotel/rooms/listeners.hpp)
    return true;
}

bool on_save_motto(Hotel& h, Connection& c, Reader& r) {
    const std::string_view motto = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (text::chars(motto) <= MAX_MOTTO) u.set_motto(motto);
    h.events.publish(h, MottoSaved{u});  // the room shows it, or the user when in none
    return true;
}

}  // namespace hotel
