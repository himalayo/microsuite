#include "hotel/messenger/friend_graph.hpp"

namespace hotel {

FriendGraph g_friends{g_users};

bool FriendGraph::befriend(int32_t x, int32_t y) {
    // Free slots have id -1, so only positive ids are users.
    if (x == y || x <= 0 || y <= 0 || !users_.find_by_id(x) || !users_.find_by_id(y) || are_friends(x, y)) return false;
    const auto [a, b] = std::minmax(x, y);
    friendships_.push_back({a, b});
    remove_requests_between(a, b);  // answered now, whichever way it went (as Arcturus's acceptFriendRequest)
    return true;
}

bool FriendGraph::unfriend(int32_t x, int32_t y) {
    const auto it = find(x, y);
    if (it == friendships_.end()) return false;
    friendships_.erase(it);
    return true;
}

bool FriendGraph::request_friendship(int32_t from, int32_t to) {
    if (from == to || from <= 0 || to <= 0 || !users_.find_by_id(from) || !users_.find_by_id(to) || are_friends(from, to) ||
        has_request(from, to) || has_request(to, from))
        return false;
    requests_.push_back({from, to});
    return true;
}

void FriendGraph::remove_user(int32_t id) {
    std::erase_if(friendships_, [id](const Friendship& f) { return f.has(id); });
    std::erase_if(requests_, [id](const FriendRequest& r) { return r.from == id || r.to == id; });
}

Relation FriendGraph::relation(int32_t me, int32_t other) const {
    const auto it = find(me, other);
    return it == friendships_.end() ? Relation::None : it->relation_of(me);
}

bool FriendGraph::set_relation(int32_t me, int32_t other, Relation r) {
    const auto it = find(me, other);
    if (it == friendships_.end()) return false;
    friendships_[size_t(it - friendships_.begin())].relation_of(me) = r;
    return true;
}

}  // namespace hotel
