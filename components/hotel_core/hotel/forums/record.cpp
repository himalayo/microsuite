#include "hotel/forums/record.hpp"

#include <cstdint>

#include "hotel/events.hpp"
#include "hotel/forums/forum.hpp"
#include "hotel/hotel.hpp"
#include "hotel/common/record.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using namespace record;

ForumState state(const cJSON* o, ForumState fallback) {
    const int32_t v = int32(o, "state", int32_t(fallback));
    return valid_forum_state(v) ? ForumState(v) : fallback;
}

}  // namespace

// The thread's own fields; its group and posts link to it.
void thread_to_record(const ForumThread& t, cJSON* o) {
    add(o, "group", t.group_id);
    add(o, "opener", t.opener_id);
    add(o, "subject", t.subject);
    add_time(o, "created", t.created_s);
    add_time(o, "updated", t.updated_s);
    add(o, "state", int32_t(t.state));
    add_bool(o, "pinned", t.pinned);
    add_bool(o, "locked", t.locked);
    add(o, "admin", t.admin_id);
    if (t.admin_at_s) add_time(o, "admin_at", t.admin_at_s);
}

void thread_from_record(const cJSON* o, ForumThread& t) {
    t.group_id = int32(o, "group", t.group_id);
    t.opener_id = int32(o, "opener", 0);
    t.subject = string(o, "subject");
    t.created_s = time_s(o, "created", t.created_s);
    t.updated_s = time_s(o, "updated", t.created_s);
    t.state = state(o, ForumState::Open);
    t.pinned = boolean(o, "pinned", false);
    t.locked = boolean(o, "locked", false);
    t.admin_id = int32(o, "admin", 0);
    t.admin_at_s = cJSON_HasObjectItem(o, "admin_at") ? time_s(o, "admin_at", 0) : 0;
}

void post_to_record(const ForumPost& p, cJSON* o) {
    add(o, "thread", p.thread_id);
    add(o, "index", p.index);
    add(o, "user", p.user_id);
    add(o, "message", p.message);
    add_time(o, "created", p.created_s);
    add(o, "state", int32_t(p.state));
    add(o, "admin", p.admin_id);
    if (p.admin_at_s) add_time(o, "admin_at", p.admin_at_s);
}

// The post's thread and id are its restorer's.
void post_from_record(const cJSON* o, ForumPost& p) {
    p.index = int32(o, "index", 0);
    p.user_id = int32(o, "user", 0);
    p.message = string(o, "message");
    p.created_s = time_s(o, "created", p.created_s);
    p.state = state(o, ForumState::Open);
    p.admin_id = int32(o, "admin", 0);
    p.admin_at_s = cJSON_HasObjectItem(o, "admin_at") ? time_s(o, "admin_at", 0) : 0;
}

void views_to_record(const ForumViews& v, cJSON* o) {
    cJSON* a = cJSON_CreateArray();
    for (const auto& [user, at] : v.by_user) {
        cJSON* pair = cJSON_CreateArray();
        cJSON_AddItemToArray(pair, cJSON_CreateNumber(user));
        cJSON_AddItemToArray(pair, cJSON_CreateNumber(double(at + unix_offset_s())));
        cJSON_AddItemToArray(a, pair);
    }
    cJSON_AddItemToObject(o, "views", a);
}

void views_from_record(const cJSON* o, ForumViews& v) {
    each_pair(o, "views", [&v](int32_t user, int32_t at) { v.by_user[user] = int64_t(at) - unix_offset_s(); });
}

void listen_user_forum_records(Hotel& h) {
    h.events.listen<UserSaving>([](Hotel&, const UserSaving& e) { add(e.record, "forum_posts", forums_of(e.user).posts); });
    h.events.listen<UserLoading>([](Hotel&, const UserLoading& e) {
        forums_of(e.user).posts = int32(e.record, "forum_posts", forums_of(e.user).posts);
    });
}

}  // namespace hotel
