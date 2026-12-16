// Group forums (Arcturus's guilds_forums_threads and guilds_forums_comments): each group with a forum has threads, each thread its
// posts, the first of them the opening one. Only data, kept by the ForumStore, which hotel/persist saves; what the forum lets whom
// do is hotel/forums/handlers.cpp's, and who may read or post is the group's own (Group::read_forum and the rest).
//
// Ids are the hotel's, of threads and of posts each, as Arcturus's: a report names a thread and a post by them alone.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hotel/users/users.hpp"

namespace hotel {

// Arcturus's ForumThreadState, of a thread or of a post. Hidden ones are seen by the group's admins and staff only.
enum class ForumState : int32_t { Open = 0, Closed = 1, HiddenByStaff = 10, HiddenByAdmin = 20 };

constexpr bool valid_forum_state(int32_t s) { return s == 0 || s == 1 || s == 10 || s == 20; }

constexpr size_t FORUM_SUBJECT_MIN = 10, FORUM_SUBJECT_MAX = 120;  // GuildForumPostThreadEvent's limits, in characters
constexpr size_t FORUM_MESSAGE_MIN = 10, FORUM_MESSAGE_MAX = 4000;
constexpr int32_t FORUM_PAGE = 20;  // the most threads or forums one list sends

struct ForumPost {
    int32_t id = 0;
    int32_t thread_id = 0;
    int32_t index = 0;  // its place in the thread, from 0
    int32_t user_id = 0;
    std::string message;
    int64_t created_s = 0;  // on core::now_us()'s clock
    ForumState state = ForumState::Open;
    int32_t admin_id = 0;  // who last hid or showed it
    int64_t admin_at_s = 0;  // and when
};

struct ForumThread {
    int32_t id = 0;
    int32_t group_id = 0;
    int32_t opener_id = 0;
    std::string subject;
    int64_t created_s = 0, updated_s = 0;  // updated: its last reply
    ForumState state = ForumState::Open;
    bool pinned = false, locked = false;
    int32_t admin_id = 0;    // who last hid or showed it
    int64_t admin_at_s = 0;  // and when
    std::vector<ForumPost> posts;  // by index: the opening post first

    const ForumPost* post(int32_t id) const;
    ForumPost* post(int32_t id);
    const ForumPost* last() const { return posts.empty() ? nullptr : &posts.back(); }
};

// Who looked at a group's forum, each user once at their last look (Arcturus's guild_forum_views), for the most viewed forums.
struct ForumViews {
    int32_t group_id = 0;
    std::map<int32_t, int64_t> by_user;  // user -> when, on core::now_us()'s clock
};

// What the forums keep of a user (forums_of(user)): how many posts they have written (Arcturus's forumPostsCount), shown by each.
struct UserForums {
    int32_t posts = 0;
};

// The user's, made the first time it is asked for (User::module_state, hotel/common/states.hpp).
inline UserForums& forums_of(User& u) { return u.module_state<UserForums>(); }
inline const UserForums& forums_of(const User& u) { return u.module_state<UserForums>(); }

class ForumStore {
public:
    // on_thread(id) after a thread, or any of its posts, is made, changed or removed; on_post(id) after a post is; on_views(group)
    // after the group's views are. hotel/persist saves each from them.
    struct Listeners {
        std::function<void(int32_t)> on_thread, on_post, on_views;
    };
    explicit ForumStore(Listeners listeners = {}) : listeners_(std::move(listeners)) {}
    ForumStore(const ForumStore&) = delete;
    ForumStore& operator=(const ForumStore&) = delete;

    // A new thread in the group with its opening post, or nullptr when the forums hold as much as they may (core::MAX_FORUM_*).
    ForumThread* start(int32_t group_id, int32_t user_id, std::string subject, std::string message, int64_t now_s);
    // A reply at the end of the thread, or nullptr when the forums are full.
    ForumPost* reply(ForumThread& t, int32_t user_id, std::string message, int64_t now_s);
    ForumThread* find(int32_t thread_id);
    // The group's threads, newest first as Arcturus lists them: pinned ones before the rest, then by their last reply.
    std::vector<const ForumThread*> threads_of(int32_t group_id) const;
    // The group's forum and everything in it gone (the group deleted).
    void remove_group(int32_t group_id);
    void changed(const ForumThread& t) { tell(listeners_.on_thread, t.id); }
    void changed(const ForumPost& p) { tell(listeners_.on_post, p.id); }

    // The user looked at the group's forum.
    void viewed(int32_t group_id, int32_t user_id, int64_t now_s);
    // When they last did, 0 for never.
    int64_t last_view(int32_t group_id, int32_t user_id) const;
    // How many looked at it since since_s.
    size_t views_since(int32_t group_id, int64_t since_s) const;
    const ForumViews* views_of(int32_t group_id) const;

    // ---- for hotel/persist ----
    // A saved thread, post or group's views made again with its saved id, to fill in; nullptr when the id is taken or not positive,
    // or a post's thread was not restored first.
    ForumThread* restore_thread(int32_t id);
    ForumPost* restore_post(int32_t id, int32_t thread_id);
    ForumViews* restore_views(int32_t group_id);
    const ForumPost* find_post(int32_t post_id) const;
    int32_t next_thread_id() const { return next_thread_; }
    int32_t next_post_id() const { return next_post_; }
    void reserve_thread_ids(int32_t next) { next_thread_ = std::max(next_thread_, next); }
    void reserve_post_ids(int32_t next) { next_post_ = std::max(next_post_, next); }
    // Once every thread and post is restored: each thread's posts in order of index, and what they hold counted toward the limits.
    void loaded();

private:
    static void tell(const std::function<void(int32_t)>& f, int32_t id) {
        if (f) f(id);
    }
    bool fits(size_t bytes) const;

    Listeners listeners_;
    std::map<int32_t, ForumThread> threads_;
    std::map<int32_t, int32_t> post_thread_;  // post id -> its thread
    std::map<int32_t, ForumViews> views_;  // by group
    size_t posts_ = 0, text_ = 0;
    int32_t next_thread_ = 1, next_post_ = 1;
};

}  // namespace hotel
