#include "hotel/friends.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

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

constexpr int64_t PRIVATE_MESSAGE_INTERVAL_US = 750 * 1000;
constexpr size_t SEARCH_MAX_LENGTH = 15;
constexpr size_t SEARCH_MAX_RESULTS = 50;  // Arcturus's hotel.messenger.search.maxresults
constexpr size_t PRIVATE_MESSAGE_MAX_BYTES = 255;

void tell(const User& to, const User& about, UpdateFriendComposer::Action action) {
    if (Connection* c = connection_of(to)) send(*c, UpdateFriendComposer{about, g_friends.relation(to.id, about.id), action});
}

char lower(char ch) { return char(std::tolower(static_cast<unsigned char>(ch))); }
bool iequals(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char x, char y) { return lower(x) == lower(y); });
}
bool icontains(std::string_view s, std::string_view part) {
    return !std::ranges::search(s, part, [](char x, char y) { return lower(x) == lower(y); }).empty();
}

// The user with this name, in any case (as MySQL's usual collation compares Arcturus's usernames), or nullptr.
User* find_by_name(std::string_view name) {
    for (User& u : g_users)
        if (u.id > 0 && iequals(u.username(), name)) return &u;
    return nullptr;
}

// s cut to at most n bytes without splitting a UTF-8 character.
std::string_view cut_utf8(std::string_view s, size_t n) {
    if (s.size() <= n) return s;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
    return s.substr(0, n);
}

// Arcturus's UserSearchResultComposer order: shorter names first, then by name in any case.
void sort_for_search(std::vector<const User*>& users) {
    std::ranges::sort(users, [](const User* a, const User* b) {
        if (a->username().size() != b->username().size()) return a->username().size() < b->username().size();
        return std::ranges::lexicographical_compare(a->username(), b->username(), [](char x, char y) { return lower(x) < lower(y); });
    });
}
}  // namespace

bool on_request_friend(Connection& c, Reader& r) {
    if (!c.authed) return true;
    const std::string_view name = r.str();
    if (!r.ok()) return false;
    if (name.empty()) return true;
    User& me = *c.user;
    User* target = find_by_name(name);
    if (!target) return send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::TargetNotFound});
    if (target == &me) return true;  // as Arcturus, which finds that "very pathetic"
    const int64_t now_s = core::now_us() / core::US_PER_S;
    if (int64_t(g_friends.friend_count(me.id)) >= max_friends(me, now_s))
        return send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::OwnListFull});
    if (int64_t(g_friends.friend_count(target->id)) >= max_friends(*target, now_s))
        return send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::TargetListFull});
    // Already friends, or a request either way: nothing new to tell them.
    if (!g_friends.request_friendship(me.id, target->id)) return true;
    if (Connection* t = connection_of(*target)) send(*t, NewFriendRequestComposer{me});
    return true;
}

bool on_remove_friends(Connection& c, Reader& r) {
    if (!c.authed) return true;
    const User& me = *c.user;
    const int32_t count = r.i32();
    std::vector<int32_t> removed;
    for (int32_t i = 0; i < count && r.ok(); i++) {
        const int32_t id = r.i32();
        if (!r.ok()) break;
        removed.push_back(id);  // as Arcturus: every id is in the answer, a friend or not
        if (!g_friends.unfriend(me.id, id)) continue;
        if (const User* other = g_users.find_by_id(id); other && id > 0) {
            const int32_t my_id[] = {me.id};
            if (Connection* oc = connection_of(*other)) send(*oc, RemoveFriendsComposer{my_id});
        }
    }
    if (!r.ok()) return false;
    return send(c, RemoveFriendsComposer{removed});
}

bool on_change_relation(Connection& c, Reader& r) {
    if (!c.authed) return true;
    const int32_t id = r.i32();
    const int32_t relation = r.i32();
    if (!r.ok()) return false;
    if (relation < 0 || relation > 3 || !g_friends.set_relation(c.user->id, id, Relation(relation))) return true;
    tell(*c.user, *g_users.find_by_id(id), UpdateFriendComposer::Action::Updated);
    return true;
}

bool on_search_user(Connection& c, Reader& r) {
    if (!c.authed) return true;
    const std::string_view raw = r.str();
    if (!r.ok()) return false;
    // No flood limit: Arcturus checks one (3 s), but never sets the time it checks, so it never applies.
    const User& me = *c.user;
    std::string term;
    for (const char ch : raw)
        if (ch != ' ') term += lower(ch);
    if (term.empty()) return true;
    if (term.size() > SEARCH_MAX_LENGTH) term.resize(SEARCH_MAX_LENGTH);

    std::vector<const User*> friends, others;
    for (const FriendRef f : g_friends.friends_of(me.id))
        if (icontains(f.user().username(), term)) friends.push_back(&f.user());
    std::vector<const User*> matches;  // LIKE 'term%', by name, at most 50, as Arcturus's searchUsers
    for (const User& u : g_users)
        if (u.id > 0 && u.username().size() >= term.size() && iequals(std::string_view{u.username()}.substr(0, term.size()), term))
            matches.push_back(&u);
    std::ranges::sort(matches, [](const User* a, const User* b) { return a->username() < b->username(); });
    if (matches.size() > SEARCH_MAX_RESULTS) matches.resize(SEARCH_MAX_RESULTS);
    for (const User* u : matches)
        if (std::ranges::none_of(friends, [u](const User* f) { return f->username() == u->username(); })) others.push_back(u);
    sort_for_search(friends);
    sort_for_search(others);
    return send(c, UserSearchResultComposer{friends, others});
}

bool on_friend_private_message(Connection& c, Reader& r) {
    if (!c.authed) return true;
    const int32_t id = r.i32();
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    User& me = *c.user;
    const int64_t now_us = core::now_us();
    if (now_us - me.last_private_message_us < PRIVATE_MESSAGE_INTERVAL_US) return true;
    me.last_private_message_us = now_us;
    if (!g_friends.are_friends(me.id, id)) return true;
    const User* to = g_users.find_by_id(id);
    if (Connection* tc = to ? connection_of(*to) : nullptr) send(*tc, FriendChatMessageComposer{me.id, cut_utf8(message, PRIVATE_MESSAGE_MAX_BYTES)});
    return true;
}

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
