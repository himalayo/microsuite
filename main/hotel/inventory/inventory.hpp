#pragma once

#include "hotel/inventory/effects.hpp"

namespace hotel::inventory {

struct UserInventory {
    explicit UserInventory(User& owner) : effects(owner) {}

    UserEffectComponent effects;
};

}  // namespace hotel::inventory
