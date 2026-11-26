#pragma once

#include "hotel/inventory/badges.hpp"
#include "hotel/inventory/club.hpp"
#include "hotel/inventory/effects.hpp"
#include "hotel/inventory/items.hpp"
#include "hotel/inventory/wardrobe.hpp"

namespace hotel::inventory {

struct UserInventory {
    explicit UserInventory(User& owner) : effects(owner), wardrobe(owner), club(owner), badges(owner), items(owner) {}

    UserEffectComponent effects;
    WardrobeComponent wardrobe;
    ClubComponent club;
    BadgesComponent badges;
    ItemsComponent items;  // furniture
};

}  // namespace hotel::inventory
