#pragma once

#include "hotel/inventory/club.hpp"
#include "hotel/inventory/effects.hpp"
#include "hotel/inventory/wardrobe.hpp"

namespace hotel::inventory {

struct UserInventory {
    explicit UserInventory(User& owner) : effects(owner) {}

    UserEffectComponent effects;
    WardrobeComponent wardrobe;
    ClubComponent club;
};

}  // namespace hotel::inventory
