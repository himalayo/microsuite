#include "hotel/forums/forums.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"

namespace hotel {

void route_forums(Router& router) {
    namespace in = packets::in;
    router.add(in::FORUM_DATA, on_forum_data);
    router.add(in::FORUM_LIST, on_forum_list);
    router.add(in::FORUM_THREADS, on_forum_threads);
    router.add(in::FORUM_POSTS, on_forum_posts);
    router.add(in::FORUM_POST, on_forum_post);
    router.add(in::FORUM_SETTINGS, on_forum_settings);
    router.add(in::FORUM_UPDATE_THREAD, on_forum_update_thread);
    router.add(in::FORUM_MODERATE_THREAD, on_forum_moderate_thread);
    router.add(in::FORUM_MODERATE_POST, on_forum_moderate_post);
}

}  // namespace hotel
