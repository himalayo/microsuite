#include "hotel/friends.hpp"

#include <limits>
#include <string_view>

#include "core/clock.hpp"
#include "core/redis.hpp"
#include "hotel/achievements.hpp"
#include "hotel/composers.hpp"
#include "hotel/messenger.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {
const char* TAG = "friends";
constexpr std::string_view FRIEND_LIST_SIZE = "FriendListSize";

void tell(const User& to, const User& about, UpdateFriendComposer::Action action) {
    if (Connection* c = connection_of(to)) send(*c, UpdateFriendComposer{about, g_friends.relation(to.id, about.id), action});
}
}  // namespace

void friends_on_user_changed(const User& user, uint32_t what) {
    constexpr uint32_t SEEN_BY_FRIENDS = changed::ONLINE | changed::IN_ROOM | changed::LOOK | changed::MOTTO | changed::GENDER;
    if (!(what & SEEN_BY_FRIENDS)) return;
    for (const FriendRef f : g_friends.friends_of(user.id)) tell(f.user(), user, UpdateFriendComposer::Action::Updated);
}

int32_t max_friends(const User& user, int64_t now_s) {
    if (allowed(user.rank->infinite_friends, false)) return std::numeric_limits<int32_t>::max();
    return user.inventory.club.active(now_s) ? MAXIMUM_FRIENDS_HC : MAXIMUM_FRIENDS;
}

bool on_accept_friend_requests(Connection& c, Reader& r) {
    if (!c.authed) return true;
    User& me = *c.user;
    const int64_t now_s = core::now_us() / core::US_PER_S;
    const int32_t count = r.i32();
    for (int32_t i = 0; i < count && r.ok(); i++) {
        const int32_t id = r.i32();
        if (!r.ok()) break;
        if (id == 0) return true;  // as Arcturus: stops at a 0
        if (g_friends.are_friends(id, me.id)) {
            g_friends.remove_requests_between(id, me.id);
            continue;
        }
        User* sender = id > 0 ? g_users.find_by_id(id) : nullptr;
        if (!sender) {
            send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::TargetNotFound});
            g_friends.remove_requests_between(id, me.id);
            continue;
        }
        if (int64_t(g_friends.friend_count(me.id)) >= max_friends(me, now_s)) {
            send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::OwnListFull});
            break;
        }
        if (int64_t(g_friends.friend_count(id)) >= max_friends(*sender, now_s)) {
            send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::TargetListFull});
            continue;
        }
        // Only a request the sender made: Arcturus would also accept one the user made themselves, as it deletes both ways first.
        if (!g_friends.has_request(id, me.id) || !g_friends.befriend(id, me.id)) continue;
        tell(me, *sender, UpdateFriendComposer::Action::Added);
        tell(*sender, me, UpdateFriendComposer::Action::Added);
        check_friend_list_size(me);
        check_friend_list_size(*sender);
    }
    return r.ok();
}

bool on_decline_friend_requests(Connection& c, Reader& r) {
    if (!c.authed) return true;
    const int32_t me = c.user->id;
    const bool all = r.boolean();
    if (!r.ok()) return false;
    if (all) {
        g_friends.remove_requests_to(me);
        return true;
    }
    const int32_t count = r.i32();
    for (int32_t i = 0; i < count && r.ok(); i++) {
        const int32_t id = r.i32();
        if (r.ok()) g_friends.remove_requests_between(id, me);
    }
    return r.ok();
}

void check_friend_list_size(User& user) {
    // Users are never removed from g_users, so the reference is still valid when the reply arrives.
    const bool queued = core::redis::query({{"HGET", "achievements", std::string(FRIEND_LIST_SIZE)}}, [&user](core::redis::Result& res) {
        if (!res.ok) return LOGW(TAG, "Redis unavailable: FriendListSize not progressed for user %ld", long(user.id));
        Achievement a;
        if (!res.replies[0].is_bulk() || !parse_achievement(FRIEND_LIST_SIZE, res.replies[0].str, a)) return;  // not in the database
        const int32_t progress = user.achievement_progress(a.id);
        int32_t amount = 1;
        if (progress > 0) {
            amount = int32_t(g_friends.friend_count(user.id)) - progress;
            if (amount < 0) return;
        }
        progress_achievement(user, a, amount);
    });
    if (!queued) LOGW(TAG, "Redis queue full: FriendListSize not progressed for user %ld", long(user.id));
}

}  // namespace hotel
