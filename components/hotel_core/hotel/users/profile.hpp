// Someone's profile and the relationships shown on it, as Arcturus's RequestUserProfileEvent and RequestProfileFriendsEvent. Every
// user is in RAM here, so one never logged in since the hotel started is answered the same as one online.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// [int32 user id]: UserProfile, for any user there is; nothing for an unknown id.
bool on_get_profile(Hotel& h, Connection& c, Reader& r);
// [int32 user id]: Relationships, the user's friends counted by the relation the user picked for them, each with one of them.
bool on_get_relationships(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
