// Someone's profile and the relationships shown on it, as Arcturus's RequestUserProfileEvent and RequestProfileFriendsEvent. Every
// user is in RAM here, so one never logged in since the hotel started is answered the same as one online.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
struct User;
class Reader;

// The user's profile, to the connection's user: the groups it lists are ProfileShowing's listeners'.
bool send_profile(Hotel& h, Connection& c, const User& user);

// [int32 user id]: UserProfile, for any user there is; nothing for an unknown id.
bool on_get_profile(Hotel& h, Connection& c, Reader& r);
// [int32 user id]: Relationships, the user's friends counted by the relation the user picked for them, each with one of them.
bool on_get_relationships(Hotel& h, Connection& c, Reader& r);

// [int32 unit]: UserTags, the tags of the user that unit is in the user's room: "Arcturus Emulator" for everyone, the base data's
// users_settings.tags default, as nothing sets them.
bool on_get_user_tags(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
