// The friend list's packets that change the graph: accepting and declining friend requests, as Arcturus's AcceptFriendRequestEvent
// and DeclineFriendRequestEvent.
#pragma once

#include <cstdint>

#include "hotel/codec.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users.hpp"

namespace hotel {

// How many friends the user may have: MAXIMUM_FRIENDS_HC while in Habbo Club, MAXIMUM_FRIENDS otherwise (as Arcturus's
// SubscriptionHabboClub sets maxFriends), no limit with acc_infinite_friends.
int32_t max_friends(const User& user, int64_t now_s);

// [int32 count][int32 user id]...: accepts the requests those users sent. Each new friendship sends UpdateFriend (added) to both
// users while online, and progresses their FriendListSize achievement. False on a malformed packet.
bool on_accept_friend_requests(Connection& c, Reader& r);

// [bool all] then, when not all, [int32 count][int32 user id]...: drops those requests, or every request to the user.
bool on_decline_friend_requests(Connection& c, Reader& r);

// Arcturus's Messenger.checkFriendSizeProgress: brings the FriendListSize achievement up to the user's friend count, after a Redis
// round trip. Nothing happens when Redis cannot be reached (logged).
void check_friend_list_size(User& user);

}  // namespace hotel
