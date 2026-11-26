// Wearing avatar effects (inventory::UserEffectComponent): activating one and choosing the one worn, as Arcturus's
// ActivateEffectEvent and EnableEffectEvent. Rooms put the chosen one on the user's unit (EffectChosen, UnitEntered:
// hotel/rooms/listeners.hpp).
#pragma once

#include "hotel/inventory/effects.hpp"
#include "hotel/protocol/codec.hpp"

namespace hotel {

struct Connection;
struct Hotel;
struct User;

// The user gets the effect, or one more of it (UserEffectComponent::create_effect), and their client is told (EffectsListAdd).
void add_effect(User& user, int32_t effect, int32_t duration = inventory::UserEffectComponent::DEFAULT_DURATION);

// [int32 effect]: an effect the user has starts (UserEffectComponent::activate); when none is left, EffectsListRemove. Nothing else
// is sent: Nitro waits for the effect to be chosen.
bool on_activate_effect(Hotel& h, Connection& c, Reader& r);
// [int32 effect]: an effect the user has becomes the one worn, activated first unless one is in use (UserEffectComponent::activate):
// EffectChosen, then EffectActivated; with none left, EffectsListRemove instead. 0 or less: none is worn (EffectChosen).
bool on_enable_effect(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
