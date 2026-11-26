// Outgoing packets of group forums, as Arcturus's guilds/forums composers write them. Each takes what it shows already looked up
// (names, ages), so it knows nothing of the hotel.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"

namespace hotel {

// A forum as the forum lists show it (Arcturus's serializeForumData). Every post counts as unread: nothing marks a forum read
// (Arcturus has no handler for the client's read marker either).
struct ShownForum {
    int32_t group_id = 0;
    std::string_view name, description, badge;
    int32_t threads = 0, posts = 0, unread = 0;
    int32_t last_thread_id = -1, last_user_id = -1;  // of the newest post, -1 for none
    std::string last_user_name;
    int32_t last_age_s = 0;
};

inline void write_forum(Writer& w, const ShownForum& f) {
    w.i32(f.group_id).str(f.name).str(f.description).str(f.badge).i32(f.threads).i32(0).i32(f.posts).i32(f.unread);
    w.i32(f.last_thread_id).i32(f.last_user_id).str(f.last_user_name).i32(f.last_age_s);
}

// The forum with what the viewer may do there (Arcturus's GuildForumDataComposer): who may read, post, start threads and moderate
// (Group's ForumAccess), why the viewer may not ("" when they may, else not_member, not_admin or not_owner), whether they may change
// the settings (the owner) and moderate.
struct ShownForumAccess {
    int32_t read = 0, post = 0, start = 0, moderate = 0;
    std::string_view read_error, post_error, start_error, moderate_error;
    bool can_change_settings = false, can_moderate = false;
};

class ForumDataComposer : public Composer {
public:
    ForumDataComposer(ShownForum forum, ShownForumAccess access)
        : Composer(packets::out::GROUP_FORUM_DATA), forum_(std::move(forum)), access_(access) {}

protected:
    void body(Writer& w) const override {
        write_forum(w, forum_);
        w.i32(access_.read).i32(access_.post).i32(access_.start).i32(access_.moderate);
        w.str(access_.read_error).str(access_.post_error).str(access_.start_error).str(access_.moderate_error).str("");
        w.boolean(access_.can_change_settings).boolean(access_.can_moderate);
    }

private:
    ShownForum forum_;
    ShownForumAccess access_;
};

// GuildForumList: a page of forums, of a list (mode: 0 most active, 1 most viewed, 2 one's own) of total.
class ForumListComposer : public Composer {
public:
    ForumListComposer(int32_t mode, int32_t total, int32_t index, std::vector<ShownForum> forums)
        : Composer(packets::out::GROUP_FORUM_LIST), mode_(mode), total_(total), index_(index), forums_(std::move(forums)) {}

protected:
    void body(Writer& w) const override {
        w.i32(mode_).i32(total_).i32(index_).i32(int32_t(forums_.size()));
        for (const ShownForum& f : forums_) write_forum(w, f);
    }

private:
    int32_t mode_, total_, index_;
    std::vector<ShownForum> forums_;
};

// A thread as shown (Arcturus's ForumThread.serialize). Unread: 0, nothing marks a thread read.
struct ShownThread {
    int32_t id = 0, opener_id = 0;
    std::string opener_name;
    std::string_view subject;
    bool pinned = false, locked = false;
    int32_t age_s = 0, posts = 0;
    int32_t last_post_id = -1, last_user_id = -1;
    std::string last_user_name;
    int32_t last_age_s = 0;
    int8_t state = 0;
    int32_t admin_id = 0;
    std::string admin_name;
    int32_t admin_age_s = 0;  // since the admin hid or showed it, 0 for never
};

inline void write_thread(Writer& w, const ShownThread& t) {
    w.i32(t.id).i32(t.opener_id).str(t.opener_name).str(t.subject).boolean(t.pinned).boolean(t.locked).i32(t.age_s).i32(t.posts);
    w.i32(0).i32(t.last_post_id).i32(t.last_user_id).str(t.last_user_name).i32(t.last_age_s).i8(t.state).i32(t.admin_id);
    w.str(t.admin_name).i32(t.admin_age_s);
}

// GuildForumThreads: a page of the group's threads.
class ForumThreadsComposer : public Composer {
public:
    ForumThreadsComposer(int32_t group_id, int32_t index, std::vector<ShownThread> threads)
        : Composer(packets::out::GROUP_FORUM_THREADS), group_id_(group_id), index_(index), threads_(std::move(threads)) {}

protected:
    void body(Writer& w) const override {
        w.i32(group_id_).i32(index_).i32(int32_t(threads_.size()));
        for (const ShownThread& t : threads_) write_thread(w, t);
    }

private:
    int32_t group_id_, index_;
    std::vector<ShownThread> threads_;
};

// [int32 group][thread]: a thread started (GROUP_FORUM_POST_THREAD, Arcturus's GuildForumThreadMessagesComposer) or changed
// (GROUP_FORUM_UPDATE_THREAD, ThreadUpdatedMessageComposer).
class ForumThreadComposer : public Composer {
public:
    ForumThreadComposer(uint16_t header, int32_t group_id, ShownThread thread)
        : Composer(header), group_id_(group_id), thread_(std::move(thread)) {}

protected:
    void body(Writer& w) const override {
        w.i32(group_id_);
        write_thread(w, thread_);
    }

private:
    int32_t group_id_;
    ShownThread thread_;
};

// A post as shown (Arcturus's ForumThreadComment.serialize): its author's name, look and how many posts they have written.
struct ShownPost {
    int32_t id = 0, index = 0, user_id = 0;
    std::string user_name, user_look;
    int32_t age_s = 0;
    std::string_view message;
    int8_t state = 0;
    int32_t admin_id = 0;
    std::string admin_name;
    int32_t admin_age_s = 0;
    int32_t user_posts = 0;
};

inline void write_post(Writer& w, const ShownPost& p) {
    w.i32(p.id).i32(p.index).i32(p.user_id).str(p.user_name).str(p.user_look).i32(p.age_s).str(p.message).i8(p.state);
    w.i32(p.admin_id).str(p.admin_name).i32(p.admin_age_s).i32(p.user_posts);
}

// [int32 group][int32 thread][post]: a reply posted (GROUP_FORUM_POST, Arcturus's GuildForumAddCommentComposer) or a post hidden or
// shown (GROUP_FORUM_UPDATE_MESSAGE, PostUpdateMessageComposer).
class ForumPostComposer : public Composer {
public:
    ForumPostComposer(uint16_t header, int32_t group_id, int32_t thread_id, ShownPost post)
        : Composer(header), group_id_(group_id), thread_id_(thread_id), post_(std::move(post)) {}

protected:
    void body(Writer& w) const override {
        w.i32(group_id_).i32(thread_id_);
        write_post(w, post_);
    }

private:
    int32_t group_id_, thread_id_;
    ShownPost post_;
};

// GuildForumComments: a page of a thread's posts, from index.
class ForumPostsComposer : public Composer {
public:
    ForumPostsComposer(int32_t group_id, int32_t thread_id, int32_t index, std::vector<ShownPost> posts)
        : Composer(packets::out::GROUP_FORUM_THREAD_MESSAGES), group_id_(group_id), thread_id_(thread_id), index_(index), posts_(std::move(posts)) {}

protected:
    void body(Writer& w) const override {
        w.i32(group_id_).i32(thread_id_).i32(index_).i32(int32_t(posts_.size()));
        for (const ShownPost& p : posts_) write_post(w, p);
    }

private:
    int32_t group_id_, thread_id_, index_;
    std::vector<ShownPost> posts_;
};

// ConnectionError: [int32 message id][int32 code][str timestamp], an HTTP-like code (Arcturus's ConnectionErrorComposer(code)). What
// the forums answer a request they refuse: 400 bad, 401 not a member, 403 not allowed, 404 no such thing, 500 not kept.
class ConnectionErrorComposer : public Composer {
public:
    explicit ConnectionErrorComposer(int32_t code) : Composer(packets::out::CONNECTION_ERROR), code_(code) {}

protected:
    void body(Writer& w) const override { w.i32(0).i32(code_).str(""); }

private:
    int32_t code_;
};

}  // namespace hotel
