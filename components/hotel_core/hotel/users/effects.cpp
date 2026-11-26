#include "hotel/users/effects.hpp"

#include <cstdint>

#include "core/clock.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using inventory::UserEffect;
using inventory::UserEffectComponent;

int64_t now_s() { return core::now_us() / core::US_PER_S; }

}  // namespace

void add_effect(User& user, int32_t effect, int32_t duration) {
    const UserEffect& e = user.inventory.effects.create_effect(effect, duration);
    send_to(user, EffectsListAddComposer{e.effect, e.duration});
}

bool on_activate_effect(Hotel&, Connection& c, Reader& r) {
    const int32_t effect = r.i32();
    if (!r.ok()) return false;
    UserEffectComponent& effects = c.user->inventory.effects;
    if (effects.find(effect) && !effects.activate(effect, now_s())) send(c, EffectsListRemoveComposer{effect});
    return true;
}

bool on_enable_effect(Hotel& h, Connection& c, Reader& r) {
    const int32_t effect = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    UserEffectComponent& effects = u.inventory.effects;
    if (effect <= 0) {
        effects.select(0);
        h.events.publish(h, EffectChosen{u});
        return true;
    }
    const UserEffect* e = effects.find(effect);
    if (!e) return true;
    // Activated when not in use, or when the one in use has run out; none left: gone from the client's list, and not worn. (Arcturus
    // activates only one not in use, so wears one that has run out again; and one with none left anyway, for ever.)
    if (!effects.activate(effect, now_s())) {
        send(c, EffectsListRemoveComposer{effect});
        return true;
    }
    effects.select(effect);
    h.events.publish(h, EffectChosen{u});  // worn in the user's room (hotel/rooms/listeners.hpp)
    send(c, EffectActivatedComposer{*e});
    return true;
}

}  // namespace hotel
