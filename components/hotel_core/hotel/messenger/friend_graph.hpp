// Friendships, as one hotel-wide list of edges between user ids. Arcturus gives every Habbo its own Messenger with copies of its
// friends' details, kept in sync by pushing changes into the other users' copies; here a friendship is stored once, and a user's
// friend list is a view of the edges that resolves each friend's User when it is read, so nothing can go stale.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <vector>

#include "hotel/users/users.hpp"

namespace hotel {

constexpr int32_t MAXIMUM_FRIENDS = 200;     // Arcturus's Messenger.MAXIMUM_FRIENDS
constexpr int32_t MAXIMUM_FRIENDS_HC = 500;  // and MAXIMUM_FRIENDS_HC
constexpr size_t FRIENDS_PER_PAGE = 750;     // friends per Friends packet, as Arcturus's FriendsComposer.getMessagesForBuddyList

// What a user marks a friend as; each side picks their own.
enum class Relation : int16_t { None = 0, Heart = 1, Smile = 2, Bobba = 3 };

class FriendGraph;

// One of a user's friends, as that user sees them: the graph and two ids, resolved when read. Read it before the graph or the
// users change; everything runs on the game thread, so a composer that builds and sends it at once is fine.
class FriendRef {
public:
    int32_t id() const { return other_; }
    const User& user() const;
    Relation relation() const;      // the relation the user, not the friend, picked
    int32_t category_id() const { return 0; }  // no categories: Arcturus never creates any

private:
    friend class FriendGraph;
    FriendRef(const FriendGraph& g, int32_t me, int32_t other) : graph_(&g), me_(me), other_(other) {}
    const FriendGraph* graph_;
    int32_t me_;
    int32_t other_;
};

class FriendGraph {
public:
    // Only ids of users in this store can become friends.
    explicit FriendGraph(const UserStore& users) : users_(users) {}
    const UserStore& users() const { return users_; }

    // False when x == y, either is not a user, or they already are friends. Drops any request between them.
    bool befriend(int32_t x, int32_t y);
    // False when they were not friends.
    bool unfriend(int32_t x, int32_t y);
    // Ends every friendship of the user, and drops every request they sent or got.
    void remove_user(int32_t id);

    bool are_friends(int32_t x, int32_t y) const { return find(x, y) != friendships_.end(); }
    size_t friend_count(int32_t id) const {
        return size_t(std::ranges::count_if(friendships_, [id](const Friendship& f) { return f.has(id); }));
    }
    // The relation me picked for other; None when they are not friends.
    Relation relation(int32_t me, int32_t other) const;
    // False when they are not friends.
    bool set_relation(int32_t me, int32_t other, Relation r);

    // me's friends as FriendRef, oldest friendship first. A lazy view of the graph: use it before the graph changes.
    auto friends_of(int32_t me) const {
        return friendships_ | std::views::filter([me](const Friendship& f) { return f.has(me); }) |
               std::views::transform([this, me](const Friendship& f) { return FriendRef{*this, me, f.other(me)}; });
    }

    // A friend request, as Arcturus's Messenger.makeFriendRequest. False when from == to, either is not a user, they already are
    // friends, or there already is a request between them, either way (Arcturus's friendRequested checks both).
    bool request_friendship(int32_t from, int32_t to);
    bool has_request(int32_t from, int32_t to) const {
        return std::ranges::any_of(requests_, [from, to](const FriendRequest& r) { return r.from == from && r.to == to; });
    }
    // Drops the requests between x and y, either way, as Arcturus's deleteFriendRequests. False when there were none.
    bool remove_requests_between(int32_t x, int32_t y) {
        return std::erase_if(requests_, [x, y](const FriendRequest& r) {
                   return (r.from == x && r.to == y) || (r.from == y && r.to == x);
               }) > 0;
    }
    // Drops every request to the user, as Arcturus's deleteAllFriendRequests.
    void remove_requests_to(int32_t to) {
        std::erase_if(requests_, [to](const FriendRequest& r) { return r.to == to; });
    }
    // The ids of the users who asked to be to's friends, oldest first: what the client lists, as Arcturus's loadFriendRequests.
    auto requests_to(int32_t to) const {
        return requests_ | std::views::filter([to](const FriendRequest& r) { return r.to == to; }) |
               std::views::transform(&FriendRequest::from);
    }

private:
    struct Friendship {
        int32_t a, b;  // a < b
        Relation rel_a = Relation::None, rel_b = Relation::None;  // a's relation to b, and b's to a

        bool has(int32_t id) const { return a == id || b == id; }
        int32_t other(int32_t id) const { return a == id ? b : a; }
        Relation& relation_of(int32_t id) { return a == id ? rel_a : rel_b; }
        Relation relation_of(int32_t id) const { return a == id ? rel_a : rel_b; }
    };

    struct FriendRequest {
        int32_t from, to;
    };

    std::vector<Friendship>::const_iterator find(int32_t x, int32_t y) const {
        const auto [a, b] = std::minmax(x, y);
        return std::ranges::find_if(friendships_, [a, b](const Friendship& f) { return f.a == a && f.b == b; });
    }

    const UserStore& users_;
    std::vector<Friendship> friendships_;
    std::vector<FriendRequest> requests_;  // in the order they were made
};

inline const User& FriendRef::user() const { return *graph_->users().find_by_id(other_); }
inline Relation FriendRef::relation() const { return graph_->relation(me_, other_); }

extern FriendGraph g_friends;  // over g_users

}  // namespace hotel
