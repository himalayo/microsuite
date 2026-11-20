#include "hotel/achievements.hpp"

#include "hotel/composers.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {
const char* TAG = "achievements";

void send_list(User& user, std::span<const AchievementLevels> achievements) {
    Connection* c = connection_of(user);
    if (c && !send(*c, InventoryAchievementsComposer{achievements}))
        LOGW(TAG, "InventoryAchievements for user %ld does not fit", long(user.id));
}
}  // namespace

void send_inventory_achievements(User& user) {
    // Users are never removed from g_users, so the reference is still valid when the reply arrives.
    const bool queued = core::redis::query({{"HGETALL", "achievements"}}, [&user](core::redis::Result& r) {
        if (!r.ok) {
            LOGW(TAG, "Redis unavailable: empty InventoryAchievements for user %ld", long(user.id));
            return send_list(user, {});
        }
        std::vector<AchievementLevels> achievements;
        if (!read_achievements(r.replies[0], achievements)) LOGW(TAG, "the achievements key is not a hash");
        send_list(user, achievements);
    });
    if (!queued) {
        LOGW(TAG, "Redis queue full: empty InventoryAchievements for user %ld", long(user.id));
        send_list(user, {});
    }
}

}  // namespace hotel
