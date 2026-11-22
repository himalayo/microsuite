#pragma once

#include "hotel/inventory/badges.hpp"
#include "hotel/inventory/club.hpp"
#include "hotel/inventory/effects.hpp"
#include "hotel/inventory/wardrobe.hpp"

namespace hotel::inventory {

struct UserInventory {
    explicit UserInventory(User& owner) : effects(owner), badges(owner) {}

    UserEffectComponent effects;
    WardrobeComponent wardrobe;
    ClubComponent club;
    BadgesComponent badges;
};

}  // namespace hotel::inventory
