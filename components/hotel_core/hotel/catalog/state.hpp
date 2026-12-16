// What the catalog keeps of each user (catalog_of(user)), in RAM only (hotel/catalog/purchase.hpp).
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

#include "hotel/users/users.hpp"

namespace hotel {

struct UserCatalog {
    // When the last purchase began, for Arcturus's cooldown; and whether one is waiting on Redis, so a second cannot spend the same
    // credits (its isPurchasingFurniture).
    int64_t last_purchase_s = 0;
    int64_t last_gift_s = 0;  // the same for gifts (its lastGiftTimestamp)
    bool purchasing = false;
    // The offers bought in the last day, with when, for the daily limits on limited editions (Arcturus's ltdPurchaseLog, which
    // counts every purchase): at most PURCHASE_LOG_MAX, the oldest forgotten first.
    std::vector<std::pair<int32_t, int64_t>> purchase_log;
};

// The user's, made the first time it is asked for (User::module_state, hotel/common/states.hpp).
inline UserCatalog& catalog_of(User& u) { return u.module_state<UserCatalog>(); }
inline const UserCatalog& catalog_of(const User& u) { return u.module_state<UserCatalog>(); }

}  // namespace hotel
