// Group forums, as Arcturus's guilds/forums handlers as Nitro sees them: a group's forum and what the viewer may do there, its
// threads and their posts, starting threads and replying, pinning, locking and hiding threads, hiding posts, the owner's settings
// of who may do what, and the lists of forums (most active, most viewed, one's own). The data is hotel/forums/forum.hpp's; the
// groups, and who is in them, hotel/groups'. Reporting a thread or a post is moderation's (hotel/moderation/reports.cpp).
//
// Where Arcturus lets a request through that its own forum would refuse (reading a forum one may not read, replying to a locked
// thread) or fails on it (a staff member who is not in the group moderating), the forum's settings are what decide here.
#pragma once

#include <cstdint>

#include "hotel/forums/composers.hpp"
#include "hotel/forums/forum.hpp"

namespace hotel {

struct Hotel;
struct Connection;
class Reader;
class Router;

// The thread and the post as shown, with their authors' names.
ShownThread shown_thread(const Hotel& h, const ForumThread& t, int64_t now_s);
ShownPost shown_post(const Hotel& h, const ForumPost& p, int64_t now_s);

bool on_forum_data(Hotel& h, Connection& c, Reader& r);
bool on_forum_list(Hotel& h, Connection& c, Reader& r);
bool on_forum_threads(Hotel& h, Connection& c, Reader& r);
bool on_forum_posts(Hotel& h, Connection& c, Reader& r);
bool on_forum_post(Hotel& h, Connection& c, Reader& r);
bool on_forum_settings(Hotel& h, Connection& c, Reader& r);
bool on_forum_update_thread(Hotel& h, Connection& c, Reader& r);
bool on_forum_moderate_thread(Hotel& h, Connection& c, Reader& r);
bool on_forum_moderate_post(Hotel& h, Connection& c, Reader& r);

// A removed group's forum goes; each user's post count is saved with them.
void listen_forums(Hotel& h);
void route_forums(Router& router);

}  // namespace hotel
