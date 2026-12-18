#include "hotel/forums/forums.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"

namespace hotel {

void route_forums(Router& router) {
    namespace in = packets::in;
    router.add(in::FORUM_DATA, on_forum_data);
    router.limit(in::FORUM_DATA, 500);  // Arcturus's GuildForumDataEvent.getRatelimit
    router.add(in::FORUM_LIST, on_forum_list);
    router.limit(in::FORUM_LIST, 500);  // Arcturus's GuildForumListEvent.getRatelimit
    router.add(in::FORUM_THREADS, on_forum_threads);
    router.limit(in::FORUM_THREADS, 500);  // Arcturus's GuildForumThreadsEvent.getRatelimit
    router.add(in::FORUM_POSTS, on_forum_posts);
    router.limit(in::FORUM_POSTS, 500);  // Arcturus's GuildForumThreadsMessagesEvent.getRatelimit
    router.add(in::FORUM_POST, on_forum_post);
    router.limit(in::FORUM_POST, 1000);  // Arcturus's GuildForumPostThreadEvent.getRatelimit
    router.add(in::FORUM_SETTINGS, on_forum_settings);
    router.limit(in::FORUM_SETTINGS, 500);  // Arcturus's GuildForumUpdateSettingsEvent.getRatelimit
    router.add(in::FORUM_UPDATE_THREAD, on_forum_update_thread);
    router.limit(in::FORUM_UPDATE_THREAD, 500);  // Arcturus's GuildForumThreadUpdateEvent.getRatelimit
    router.add(in::FORUM_MODERATE_THREAD, on_forum_moderate_thread);
    router.limit(in::FORUM_MODERATE_THREAD, 500);  // Arcturus's GuildForumModerateThreadEvent.getRatelimit
    router.add(in::FORUM_MODERATE_POST, on_forum_moderate_post);
    router.limit(in::FORUM_MODERATE_POST, 500);  // Arcturus's GuildForumModerateMessageEvent.getRatelimit
}

}  // namespace hotel
