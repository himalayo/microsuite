#include "hotel/users/user_events.hpp"

#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {
const char* TAG = "user_events";
}  // namespace

void schedule_user_changes(Hotel& h) {
    if (h.user_changes_posted) return;
    h.user_changes_posted = platform::post([&h] { flush_user_changes(h); });
    if (!h.user_changes_posted) LOGW(TAG, "game thread queue full: user changes wait for housekeeping");
}

void flush_user_changes(Hotel& h) {
    h.user_changes_posted = false;
    for (const int32_t id : h.users.take_changed())  // a change while they are told is taken on the next flush
        if (User* u = h.users.find_by_id(id))
            if (const uint32_t what = u->take_changes()) h.events.publish(h, UserChanged{*u, what});
}

}  // namespace hotel
