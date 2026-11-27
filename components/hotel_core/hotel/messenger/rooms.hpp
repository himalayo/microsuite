// The messenger's ways into rooms: inviting friends to one's room, following a friend into theirs, and being sent to some busy
// room to make friends in, as Arcturus's InviteFriendsEvent, StalkFriendEvent and FindNewFriendsEvent.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// [int32 count][int32 user]...[str message]: RoomInvite with the message to each of them online who takes invites. A muted user
// invites nobody. (Arcturus's word filter is not applied: there is none here.)
bool on_send_room_invite(Hotel& h, Connection& c, Reader& r);

// [int32 friend]: RoomForward to the friend's room; FollowFriendFailed when they are no friend, offline or in no room; a whisper,
// to the user alone, when they are in the same room.
bool on_follow_friend(Hotel& h, Connection& c, Reader& r);

// RoomForward to a loaded room with someone in it, of a category the user's rank may see, the categories taken in a random order
// (Arcturus takes the first such room of each); FindFriendsProcessResult(false) when there is none.
bool on_find_new_friends(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
