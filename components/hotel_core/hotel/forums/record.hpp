// What the forums save (hotel/persist): a thread's record in the forum_threads hash, a post's in forum_posts (each post apart, as a
// thread may hold thousands of up to 4000 characters each), a group's views in forum_views, and each user's post count with the
// user (listen_user_forum_records).
#pragma once

struct cJSON;

namespace hotel {

struct Hotel;
struct ForumThread;
struct ForumPost;
struct ForumViews;

void thread_to_record(const ForumThread& t, cJSON* record);
void thread_from_record(const cJSON* record, ForumThread& t);
void post_to_record(const ForumPost& p, cJSON* record);
void post_from_record(const cJSON* record, ForumPost& p);
void views_to_record(const ForumViews& v, cJSON* record);
void views_from_record(const cJSON* record, ForumViews& v);

void listen_user_forum_records(Hotel& h);

}  // namespace hotel
