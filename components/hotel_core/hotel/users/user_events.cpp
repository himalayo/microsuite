#include "hotel/users/user_events.hpp"

#include "hotel/messenger/friends.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {
const char* TAG = "user_events";
bool g_flush_posted = false;

// Every listener, in the order they are told: listener(user, changed:: bits).
constexpr void (*LISTENERS[])(const User&, uint32_t) = {
    friends_on_user_changed,
};
}  // namespace

void schedule_user_changes() {
    if (g_flush_posted) return;
    g_flush_posted = platform::post([] { flush_user_changes(); });
    if (!g_flush_posted) LOGW(TAG, "game thread queue full: user changes wait for housekeeping");
}

// Only g_users' users: a store made for a test has no listeners.
void flush_user_changes() {
    g_flush_posted = false;
    for (User& u : g_users)
        if (const uint32_t what = u.take_changes())
            for (auto listener : LISTENERS) listener(u, what);
}

}  // namespace hotel
