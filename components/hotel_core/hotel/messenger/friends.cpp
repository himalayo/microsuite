#include "hotel/messenger/friends.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "core/clock.hpp"
#include "core/redis.hpp"
#include "hotel/common/text.hpp"
#include "hotel/messenger/composers.hpp"
#include "hotel/messenger/friend_graph.hpp"
#include "hotel/messenger/rooms.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {
const char* TAG = "friends";
using text::icontains;
using text::iequals;
using text::lower;

constexpr int64_t PRIVATE_MESSAGE_INTERVAL_US = 750 * 1000;
constexpr size_t SEARCH_MAX_LENGTH = 15;
constexpr size_t SEARCH_MAX_RESULTS = 50;  // Arcturus's hotel.messenger.search.maxresults
constexpr size_t PRIVATE_MESSAGE_MAX_BYTES = 255;

void tell(const FriendGraph& friends, const User& to, const User& about, UpdateFriendComposer::Action action) {
    if (Connection* c = connection_of(to)) send(*c, UpdateFriendComposer{about, friends.relation(to.id, about.id), action});
}


// The user with this name, in any case (as MySQL's usual collation compares Arcturus's usernames), or nullptr.
User* find_by_name(UserStore& users, std::string_view name) {
    for (User& u : users)
        if (u.id > 0 && iequals(u.username(), name)) return &u;
    return nullptr;
}

// Arcturus's UserSearchResultComposer order: shorter names first, then by name in any case.
void sort_for_search(std::vector<const User*>& users) {
    std::ranges::sort(users, [](const User* a, const User* b) {
        if (a->username().size() != b->username().size()) return a->username().size() < b->username().size();
        return std::ranges::lexicographical_compare(a->username(), b->username(), [](char x, char y) { return lower(x) < lower(y); });
    });
}
}  // namespace

bool on_request_friend(Hotel& h, Connection& c, Reader& r) {
    const std::string_view name = r.str();
    if (!r.ok()) return false;
    if (name.empty()) return true;
    User& me = *c.user;
    User* target = find_by_name(h.users, name);
    if (!target) return send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::TargetNotFound});
    if (target == &me) return true;  // as Arcturus, which finds that "very pathetic"
    const int64_t now_s = core::now_us() / core::US_PER_S;
    // Counting the requests the user has waiting too, unlike Arcturus: requests are saved and kept until answered, so without them one
    // user could ask everyone in the hotel, a request every half second, and never stop.
    if (int64_t(h.friends.friend_count(me.id) + h.friends.requests_from(me.id)) >= max_friends(me, now_s))
        return send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::OwnListFull});
    if (int64_t(h.friends.friend_count(target->id)) >= max_friends(*target, now_s))
        return send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::TargetListFull});
    // Already friends, or a request either way: nothing new to tell them.
    if (!h.friends.request_friendship(me.id, target->id)) return true;
    if (Connection* t = connection_of(*target)) send(*t, NewFriendRequestComposer{me});
    return true;
}

bool on_remove_friends(Hotel& h, Connection& c, Reader& r) {
    const User& me = *c.user;
    const int32_t count = r.i32();
    std::vector<int32_t> removed;
    for (int32_t i = 0; i < count && r.ok(); i++) {
        const int32_t id = r.i32();
        if (!r.ok()) break;
        removed.push_back(id);  // as Arcturus: every id is in the answer, a friend or not
        if (!h.friends.unfriend(me.id, id)) continue;
        if (const User* other = h.users.find_by_id(id); other && id > 0) {
            const int32_t my_id[] = {me.id};
            if (Connection* oc = connection_of(*other)) send(*oc, RemoveFriendsComposer{my_id});
        }
    }
    if (!r.ok()) return false;
    return send(c, RemoveFriendsComposer{removed});
}

bool on_change_relation(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t relation = r.i32();
    if (!r.ok()) return false;
    if (relation < 0 || relation > 3 || !h.friends.set_relation(c.user->id, id, Relation(relation))) return true;
    tell(h.friends, *c.user, *h.users.find_by_id(id), UpdateFriendComposer::Action::Updated);
    return true;
}

bool on_search_user(Hotel& h, Connection& c, Reader& r) {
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
    for (const FriendRef f : h.friends.friends_of(me.id))
        if (icontains(f.user().username(), term)) friends.push_back(&f.user());
    std::vector<const User*> matches;  // LIKE 'term%', by name, at most 50, as Arcturus's searchUsers
    for (const User& u : h.users)
        if (u.id > 0 && text::istarts_with(u.username(), term))
            matches.push_back(&u);
    std::ranges::sort(matches, [](const User* a, const User* b) { return a->username() < b->username(); });
    if (matches.size() > SEARCH_MAX_RESULTS) matches.resize(SEARCH_MAX_RESULTS);
    for (const User* u : matches)
        if (std::ranges::none_of(friends, [u](const User* f) { return f->username() == u->username(); })) others.push_back(u);
    sort_for_search(friends);
    sort_for_search(others);
    return send(c, UserSearchResultComposer{friends, others});
}

bool on_friend_private_message(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    User& me = *c.user;
    const int64_t now_us = core::now_us();
    if (me.last_private_message_us != INT64_MIN && now_us - me.last_private_message_us < PRIVATE_MESSAGE_INTERVAL_US) return true;
    me.last_private_message_us = now_us;
    if (!h.friends.are_friends(me.id, id)) return true;
    const User* to = h.users.find_by_id(id);
    if (Connection* tc = to ? connection_of(*to) : nullptr) send(*tc, FriendChatMessageComposer{me.id, text::cut_bytes(message, PRIVATE_MESSAGE_MAX_BYTES)});
    return true;
}

void friends_on_user_changed(Hotel& h, const UserChanged& e) {
    // As Arcturus's Messenger.connectionChanged: coming online or going, entering a room or leaving it, and a new name. New clothes
    // or a motto the friends see when they next load their list.
    constexpr uint32_t SEEN_BY_FRIENDS = changed::ONLINE | changed::IN_ROOM | changed::USERNAME;
    if (!(e.what & SEEN_BY_FRIENDS)) return;
    const User& user = e.user;
    for (const FriendRef f : h.friends.friends_of(user.id)) tell(h.friends, f.user(), user, UpdateFriendComposer::Action::Updated);
}

void friends_on_user_removing(Hotel& h, const UserRemoving& e) {
    const int32_t gone[] = {e.user.id};
    const RemoveFriendsComposer removed{gone};
    SharedPacket shared{removed};
    for (const FriendRef f : h.friends.friends_of(e.user.id))
        if (Connection* c = connection_of(f.user())) shared.send(*c);
    h.friends.remove_user(e.user.id);
}

int32_t max_friends(const User& user, int64_t now_s) {
    if (allowed(user.rank().infinite_friends, false)) return std::numeric_limits<int32_t>::max();
    return user.inventory.club.active(now_s) ? MAXIMUM_FRIENDS_HC : MAXIMUM_FRIENDS;
}

bool on_accept_friend_requests(Hotel& h, Connection& c, Reader& r) {
    User& me = *c.user;
    const int64_t now_s = core::now_us() / core::US_PER_S;
    const int32_t count = r.i32();
    for (int32_t i = 0; i < count && r.ok(); i++) {
        const int32_t id = r.i32();
        if (!r.ok()) break;
        if (id == 0) return true;  // as Arcturus: stops at a 0
        if (h.friends.are_friends(id, me.id)) {
            h.friends.remove_requests_between(id, me.id);
            continue;
        }
        User* sender = id > 0 ? h.users.find_by_id(id) : nullptr;
        if (!sender) {
            send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::TargetNotFound});
            h.friends.remove_requests_between(id, me.id);
            continue;
        }
        if (int64_t(h.friends.friend_count(me.id)) >= max_friends(me, now_s)) {
            send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::OwnListFull});
            break;
        }
        if (int64_t(h.friends.friend_count(id)) >= max_friends(*sender, now_s)) {
            send(c, FriendRequestErrorComposer{FriendRequestErrorComposer::Error::TargetListFull});
            continue;
        }
        // Only a request the sender made: Arcturus would also accept one the user made themselves, as it deletes both ways first.
        if (!h.friends.has_request(id, me.id) || !h.friends.befriend(id, me.id)) continue;
        tell(h.friends, me, *sender, UpdateFriendComposer::Action::Added);
        tell(h.friends, *sender, me, UpdateFriendComposer::Action::Added);
        h.events.publish(h, FriendshipMade{me, *sender});
    }
    return r.ok();
}

bool on_decline_friend_requests(Hotel& h, Connection& c, Reader& r) {
    const int32_t me = c.user->id;
    const bool all = r.boolean();
    if (!r.ok()) return false;
    if (all) {
        h.friends.remove_requests_to(me);
        return true;
    }
    const int32_t count = r.i32();
    for (int32_t i = 0; i < count && r.ok(); i++) {
        const int32_t id = r.i32();
        if (r.ok()) h.friends.remove_requests_between(id, me);
    }
    return r.ok();
}

namespace {

// RequestInitFriends: MessengerInit, then the friend list in pages, at least one, as Arcturus's RequestInitFriendsEvent.
bool on_friends_init(Hotel& h, Connection& c, Reader&) {
    if (!send(c, MessengerInitComposer{*c.user})) return false;
    const size_t count = h.friends.friend_count(c.user->id);
    const int32_t pages = int32_t((count + FRIENDS_PER_PAGE - 1) / FRIENDS_PER_PAGE);  // 0 with no friends, as Arcturus
    for (int32_t page = 0; page < std::max<int32_t>(pages, 1); page++)
        if (!send(c, FriendsComposer{h.friends, *c.user, pages, page})) return false;
    return true;
}

bool on_friend_requests(Hotel& h, Connection& c, Reader&) { return send(c, LoadFriendRequestsComposer{h.friends, *c.user}); }

// [int32 user id][int32 relations][int32 relation][int32 friends][int32 friend id][str username][str look]...: for heart, smile
// and bobba in turn, those with any friends, each shown with the first of them. (Arcturus picks one at random.)
class RelationshipsComposer : public Composer {
public:
    RelationshipsComposer(const User& user, const FriendGraph& friends) : Composer(packets::out::RELATIONSHIPS), user_(user) {
        for (const auto f : friends.friends_of(user.id)) {
            const int r = int(f.relation());
            if (r < 1 || r > 3) continue;
            Shown& s = shown_[r - 1];
            if (s.count++ == 0) s.first = &f.user();
        }
    }

protected:
    void body(Writer& w) const override {
        int32_t n = 0;
        for (const Shown& s : shown_) n += s.count > 0;
        w.i32(user_.id).i32(n);
        for (size_t i = 0; i < shown_.size(); i++) {
            const Shown& s = shown_[i];
            if (s.count == 0) continue;
            w.i32(int32_t(i + 1)).i32(s.count).i32(s.first->id).str(s.first->username()).str(s.first->look());
        }
    }

private:
    struct Shown {
        int32_t count = 0;
        const User* first = nullptr;
    };
    const User& user_;
    std::array<Shown, 3> shown_{};
};

// [int32 user id]: Relationships, the user's friends counted by the relation the user picked for them, each with one of them.
bool on_get_relationships(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const User* user = h.users.find_by_id(id);
    if (!user) return true;
    return send(c, RelationshipsComposer{*user, h.friends});
}

// What the profile shows of the user's friends (ProfileShowing).
void profile_friends(Hotel& h, const ProfileShowing& e) {
    e.friends = int32_t(h.friends.friend_count(e.user.id));
    e.viewer_is_friend = h.friends.are_friends(e.viewer.id, e.user.id);
    e.viewer_requested = h.friends.has_request(e.viewer.id, e.user.id);
}

}  // namespace

void listen_messenger(Events& events) {
    events.listen<UserChanged>(friends_on_user_changed);
    events.listen<UserRemoving>(friends_on_user_removing);
    events.listen<ProfileShowing>(profile_friends);
}

void route_messenger(Router& router) {
    namespace in = packets::in;
    router.add(in::REQUEST_FRIENDS_INIT, on_friends_init);
    router.add(in::FRIEND_REQUESTS, on_friend_requests);
    router.add(in::ACCEPT_FRIEND_REQUESTS, on_accept_friend_requests);
    router.limit(in::ACCEPT_FRIEND_REQUESTS, 500);  // Arcturus's AcceptFriendRequestEvent.getRatelimit
    router.add(in::DECLINE_FRIEND_REQUESTS, on_decline_friend_requests);
    router.add(in::REQUEST_FRIEND, on_request_friend);
    router.limit(in::REQUEST_FRIEND, 500);  // Arcturus's FriendRequestEvent.getRatelimit
    router.add(in::REMOVE_FRIENDS, on_remove_friends);
    router.add(in::CHANGE_RELATION, on_change_relation);
    router.add(in::SEARCH_USER, on_search_user);
    router.add(in::FRIEND_PRIVATE_MESSAGE, on_friend_private_message);
    router.add(in::SEND_ROOM_INVITE, on_send_room_invite);
    router.limit(in::SEND_ROOM_INVITE, 500);  // Arcturus's InviteFriendsEvent.getRatelimit
    router.add(in::FOLLOW_FRIEND, on_follow_friend);
    router.add(in::FIND_NEW_FRIENDS, on_find_new_friends);
    router.add(in::GET_RELATIONSHIPS, on_get_relationships);
}

}  // namespace hotel
