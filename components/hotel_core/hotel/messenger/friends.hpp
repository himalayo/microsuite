// The friend list's packets that change the graph: accepting and declining friend requests, as Arcturus's AcceptFriendRequestEvent
// and DeclineFriendRequestEvent.
#pragma once

#include <cstdint>

#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

class Router;

// How many friends the user may have: MAXIMUM_FRIENDS_HC while in Habbo Club, MAXIMUM_FRIENDS otherwise (as Arcturus's
// SubscriptionHabboClub sets maxFriends), no limit with acc_infinite_friends.
int32_t max_friends(const User& user, int64_t now_s);

// [int32 count][int32 user id]...: accepts the requests those users sent. Each new friendship sends UpdateFriend (added) to both
// users while online, and tells FriendshipMade (hotel/events.hpp). False on a malformed packet.
bool on_accept_friend_requests(Hotel& h, Connection& c, Reader& r);

// [bool all] then, when not all, [int32 count][int32 user id]...: drops those requests, or every request to the user.
bool on_decline_friend_requests(Hotel& h, Connection& c, Reader& r);

// [str username]: asks that user to be friends (Arcturus's FriendRequestEvent). They get NewFriendRequest while online; a full list
// or an unknown name gets FriendRequestError. Only users who have logged in since boot can be found.
bool on_request_friend(Hotel& h, Connection& c, Reader& r);

// [int32 count][int32 user id]...: ends those friendships (Arcturus's RemoveFriendEvent). The user gets one UpdateFriend removing
// them all, each online ex-friend one removing the user.
bool on_remove_friends(Hotel& h, Connection& c, Reader& r);

// [int32 user id][int32 relation 0-3]: the relation the user picks for that friend; answered with UpdateFriend.
bool on_change_relation(Hotel& h, Connection& c, Reader& r);

// [str name]: UserSearchResult, with the users whose names start with it (spaces taken out, at most 15
// letters, any case), friends first (theirs: names containing it), at most 50 others, as Arcturus's SearchUserEvent.
bool on_search_user(Hotel& h, Connection& c, Reader& r);

// [int32 friend id][str message]: sends a friend the message (at most 255 bytes) while they are online, at most one every 750 ms, as
// Arcturus's FriendPrivateMessageEvent. Messages to offline friends are dropped, as Arcturus does unless it keeps chat logs.
bool on_friend_private_message(Hotel& h, Connection& c, Reader& r);

// UserChanged: a change friends can see (online, in a room, look, motto, gender) sends UpdateFriend to each online friend, as
// Arcturus's Messenger.connectionChanged does on login and logout.
void friends_on_user_changed(Hotel& h, const UserChanged& e);

// UserRemoving: each online friend gets RemoveFriends, then every friendship and friend request of the user goes.
void friends_on_user_removing(Hotel& h, const UserRemoving& e);

// The messenger's listeners (friends_on_user_changed, friends_on_user_removing) and packets (hotel/protocol/router.hpp), the
// friend list and its requests among them.
void listen_messenger(Events& events);
void route_messenger(Router& router);

}  // namespace hotel
