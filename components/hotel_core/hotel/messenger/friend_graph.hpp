// Friendships, as one hotel-wide list of edges between user ids. Arcturus gives every Habbo its own Messenger with copies of its
// friends' details, kept in sync by pushing changes into the other users' copies; here a friendship is stored once, and a user's
// friend list is a view of the edges that resolves each friend's User when it is read, so nothing can go stale.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <ranges>
#include <vector>

#include "hotel/users/users.hpp"

namespace hotel {

// Arcturus's Messenger.MAXIMUM_FRIENDS and MAXIMUM_FRIENDS_HC, as the base data's hotel.users.max.friends and
// hotel.users.max.friends.hc set them (its own defaults are 200 and 500).
constexpr int32_t MAXIMUM_FRIENDS = 300;
constexpr int32_t MAXIMUM_FRIENDS_HC = 1100;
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
    // Only ids of users in this store can become friends. on_change(x, y) is called after anything between x and y changed: their
    // friendship, a relation either picked, or a request either way (hotel/persist saves the pair from it).
    explicit FriendGraph(const UserStore& users, std::function<void(int32_t, int32_t)> on_change = {})
        : users_(users), on_change_(std::move(on_change)) {}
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
    // How many requests the user sent that are waiting.
    size_t requests_from(int32_t from) const {
        return size_t(std::ranges::count(requests_, from, &FriendRequest::from));
    }
    // Drops the requests between x and y, either way, as Arcturus's deleteFriendRequests. False when there were none.
    bool remove_requests_between(int32_t x, int32_t y);
    // Drops every request to the user, as Arcturus's deleteAllFriendRequests.
    void remove_requests_to(int32_t to);
    // The ids of the users who asked to be to's friends, oldest first: what the client lists, as Arcturus's loadFriendRequests.
    auto requests_to(int32_t to) const {
        return requests_ | std::views::filter([to](const FriendRequest& r) { return r.to == to; }) |
               std::views::transform(&FriendRequest::from);
    }

    // ---- for hotel/persist: saving and loading, without on_change ----
    // The request's place in the order requests were made, or -1 when there is none.
    int64_t request_order(int32_t from, int32_t to) const {
        const auto it = std::ranges::find_if(requests_, [from, to](const FriendRequest& r) { return r.from == from && r.to == to; });
        return it == requests_.end() ? -1 : it->order;
    }
    // A saved friendship or request, as befriend and request_friendship would check them; requests in order of order.
    bool restore_friendship(int32_t x, int32_t y, Relation x_to_y, Relation y_to_x);
    bool restore_request(int32_t from, int32_t to, int64_t order);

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
        int64_t order;  // next_order_ when it was made: requests_ is in this order
    };

    void changed(int32_t x, int32_t y) {
        if (on_change_) on_change_(x, y);
    }

    std::vector<Friendship>::const_iterator find(int32_t x, int32_t y) const {
        const auto [a, b] = std::minmax(x, y);
        return std::ranges::find_if(friendships_, [a, b](const Friendship& f) { return f.a == a && f.b == b; });
    }

    const UserStore& users_;
    std::function<void(int32_t, int32_t)> on_change_;
    std::vector<Friendship> friendships_;
    std::vector<FriendRequest> requests_;  // in the order they were made
    int64_t next_order_ = 1;
};

inline const User& FriendRef::user() const { return *graph_->users().find_by_id(other_); }
inline Relation FriendRef::relation() const { return graph_->relation(me_, other_); }

}  // namespace hotel
