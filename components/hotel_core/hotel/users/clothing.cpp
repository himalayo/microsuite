#include "hotel/users/clothing.hpp"

#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {
const char* TAG = "clothing";

void send_lists(User& user, const std::vector<int32_t>& set_ids, const std::vector<std::string>& names) {
    Connection* c = connection_of(user);
    if (c && !send(*c, UserClothesComposer{set_ids, names})) LOGW(TAG, "UserClothes for user %ld does not fit", long(user.id));
}
}  // namespace

void send_user_clothes(User& user) {
    const auto owned = user.inventory.wardrobe.clothing();
    if (owned.empty()) return send_lists(user, {}, {});

    std::vector<core::redis::Command> commands;
    for (int32_t id : owned) commands.push_back(clothing_query(id));
    // Users are never removed from g_users, so the reference is still valid when the reply arrives.
    const bool queued = core::redis::query(std::move(commands), [&user](core::redis::Result& r) {
        if (!r.ok) {
            LOGW(TAG, "Redis unavailable: empty UserClothes for user %ld", long(user.id));
            return send_lists(user, {}, {});
        }
        std::vector<int32_t> set_ids;
        std::vector<std::string> names;
        for (const auto& reply : r.replies) add_clothing(reply, set_ids, names);
        send_lists(user, set_ids, names);
    });
    if (!queued) {
        LOGW(TAG, "Redis queue full: empty UserClothes for user %ld", long(user.id));
        send_lists(user, {}, {});
    }
}

}  // namespace hotel
