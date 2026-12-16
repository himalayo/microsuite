// Someone's profile, as Arcturus's RequestUserProfileEvent (the relationships shown on it are the messenger's: hotel/messenger/). Every
// user is in RAM here, so one never logged in since the hotel started is answered the same as one online.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
struct User;
class Reader;

// The user's profile, to the connection's user: the groups it lists and its friends are ProfileShowing's listeners'.
bool send_profile(Hotel& h, Connection& c, const User& user);

// [int32 user id]: UserProfile, for any user there is; nothing for an unknown id.
bool on_get_profile(Hotel& h, Connection& c, Reader& r);

// [int32 unit]: UserTags, the tags of the user that unit is in the user's room: "Arcturus Emulator" for everyone, the base data's
// users_settings.tags default, as nothing sets them.
bool on_get_user_tags(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
