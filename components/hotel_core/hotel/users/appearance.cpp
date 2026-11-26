#include "hotel/users/appearance.hpp"

#include <string>
#include <string_view>

#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

// [str look][str gender]: Arcturus's UpdateUserLookComposer, the user's own new clothes.
class UpdateLookComposer : public Composer {
public:
    explicit UpdateLookComposer(const User& u) : Composer(packets::out::UPDATE_LOOK), user_(u) {}

protected:
    void body(Writer& w) const override { w.str(user_.look()).str(user_.gender()); }

private:
    const User& user_;
};

}  // namespace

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
