#include "hotel/inventory/effects.hpp"

#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel::inventory {

bool UserEffectComponent::notify(const UserEffect& effect) {
    Connection* conn = connection_of(owner_);
    return conn && send(*conn, EffectsListAddComposer{effect.effect, effect.duration});
}

}  // namespace hotel::inventory
