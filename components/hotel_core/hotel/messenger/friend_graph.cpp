#include "hotel/messenger/friend_graph.hpp"

#include <algorithm>
#include <vector>

namespace hotel {

namespace {
// Only positive ids are users.
bool can_pair(const UserStore& users, int32_t x, int32_t y) {
    return x != y && x > 0 && y > 0 && users.find_by_id(x) && users.find_by_id(y);
}
}  // namespace

bool FriendGraph::befriend(int32_t x, int32_t y) {
    if (!can_pair(users_, x, y) || are_friends(x, y)) return false;
    const auto [a, b] = std::minmax(x, y);
    friendships_.push_back({a, b});
    // Answered now, whichever way it went (as Arcturus's acceptFriendRequest).
    std::erase_if(requests_, [a, b](const FriendRequest& r) { return (r.from == a && r.to == b) || (r.from == b && r.to == a); });
    changed(a, b);
    return true;
}

bool FriendGraph::unfriend(int32_t x, int32_t y) {
    const auto it = find(x, y);
    if (it == friendships_.end()) return false;
    friendships_.erase(it);
    changed(x, y);
    return true;
}

bool FriendGraph::request_friendship(int32_t from, int32_t to) {
    if (!can_pair(users_, from, to) || are_friends(from, to) || has_request(from, to) || has_request(to, from)) return false;
    requests_.push_back({from, to, next_order_++});
    changed(from, to);
    return true;
}

bool FriendGraph::remove_requests_between(int32_t x, int32_t y) {
    if (std::erase_if(requests_, [x, y](const FriendRequest& r) {
            return (r.from == x && r.to == y) || (r.from == y && r.to == x);
        }) == 0)
        return false;
    changed(x, y);
    return true;
}

void FriendGraph::remove_requests_to(int32_t to) {
    std::vector<int32_t> from;
    for (const FriendRequest& r : requests_)
        if (r.to == to) from.push_back(r.from);
    std::erase_if(requests_, [to](const FriendRequest& r) { return r.to == to; });
    for (int32_t f : from) changed(f, to);
}

void FriendGraph::remove_user(int32_t id) {
    std::vector<int32_t> others;
    for (const Friendship& f : friendships_)
        if (f.has(id)) others.push_back(f.other(id));
    for (const FriendRequest& r : requests_)
        if (r.from == id || r.to == id) others.push_back(r.from == id ? r.to : r.from);
    std::erase_if(friendships_, [id](const Friendship& f) { return f.has(id); });
    std::erase_if(requests_, [id](const FriendRequest& r) { return r.from == id || r.to == id; });
    for (int32_t other : others) changed(id, other);
}

bool FriendGraph::restore_friendship(int32_t x, int32_t y, Relation x_to_y, Relation y_to_x) {
    if (!can_pair(users_, x, y) || are_friends(x, y)) return false;
    Friendship& f = friendships_.emplace_back(std::min(x, y), std::max(x, y));
    f.relation_of(x) = x_to_y;
    f.relation_of(y) = y_to_x;
    return true;
}

bool FriendGraph::restore_request(int32_t from, int32_t to, int64_t order) {
    if (!can_pair(users_, from, to) || are_friends(from, to) || has_request(from, to) || has_request(to, from)) return false;
    requests_.push_back({from, to, order});
    next_order_ = std::max(next_order_, order + 1);
    return true;
}

Relation FriendGraph::relation(int32_t me, int32_t other) const {
    const auto it = find(me, other);
    return it == friendships_.end() ? Relation::None : it->relation_of(me);
}

bool FriendGraph::set_relation(int32_t me, int32_t other, Relation r) {
    const auto it = find(me, other);
    if (it == friendships_.end()) return false;
    Relation& mine = friendships_[size_t(it - friendships_.begin())].relation_of(me);
    if (mine == r) return true;
    mine = r;
    changed(me, other);
    return true;
}

}  // namespace hotel
