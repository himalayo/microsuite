// Ignoring someone in the same room (User::ignored), as Arcturus's IgnoreRoomUserEvent and UnIgnoreRoomUserEvent: the user is no
// longer sent their room chat (hotel/rooms/chat.cpp) and is told who they ignore whenever one of them enters a room the other is in
// (hotel/rooms/entry.cpp). Kept with the user and saved.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;
struct User;

// [str username]: someone else in the user's room is ignored, and the user told (IgnoreResult IGNORED); UserIgnored is published.
// Ignoring someone already ignored says so again.
bool on_ignore_user(Hotel& h, Connection& c, Reader& r);
// [str username]: someone in the user's room is no longer ignored, and the user told (IgnoreResult UNIGNORED), whether they were
// or not. (Arcturus also refuses while that someone is muted.)
bool on_unignore_user(Hotel& h, Connection& c, Reader& r);

// u ignores target from now on, and is told (IgnoreResult IGNORED), whether they did already or not; UserIgnored is published.
void ignore_user(Hotel& h, User& u, User& target);

}  // namespace hotel
