// host_test: link hotel_core
// Host tests for group forums (hotel/forums): who may start threads and reply by the forum's settings, the lengths a post must have,
// a locked thread, hiding posts and threads, the owner's settings, a removed group taking its forum, the limits of what the forums
// hold, and what is saved of threads, posts, views and a user. Run with scripts/host_test.sh.
#include <cstdint>
#include <string>
#include <vector>

#include "cJSON.h"
#include "core/config.hpp"
#include "helpers.hpp"
#include "hotel/events.hpp"
#include "hotel/forums/forum.hpp"
#include "hotel/forums/record.hpp"
#include "hotel/groups/membership.hpp"

namespace {

namespace in = hotel::packets::in;
using hotel::ForumAccess;
using hotel::ForumState;
using hotel::ForumThread;
using hotel::Group;
using hotel::GroupRank;
using hotel::User;

const std::string LONG = "a message long enough to post";

void send_from(int fd, uint16_t header, const std::vector<uint8_t>& body) {
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
    fake::run_posted();
}

User* online(int fd, const char* name) {
    CHECK(login(fd, token_for(name)));
    fake::run_posted();
    User* u = g_hotel.users.find_by_username(name);
    CHECK(u != nullptr);
    if (u) u->nux = false;
    return u;
}

// The code of the ConnectionError sent to fd, 0 for none.
int32_t error_to(int fd) {
    const fake::Sent* s = sent_with(fd, hotel::packets::out::CONNECTION_ERROR);
    if (!s) return 0;
    BodyReader r{s->bytes};
    r.i32();
    return r.i32();
}

// The key of the BubbleAlert sent to fd, "" for none.
std::string bubble_to(int fd) {
    const fake::Sent* s = sent_with(fd, hotel::packets::out::BUBBLE_ALERT);
    if (!s) return "";
    BodyReader r{s->bytes};
    return r.str();
}

void post(int fd, int32_t group, int32_t thread, std::string_view subject, std::string_view message) {
    std::vector<uint8_t> b;
    put_i32(b, group);
    put_i32(b, thread);
    put_str(b, subject);
    put_str(b, message);
    fake::now_us += core::US_PER_S;  // past the packet's limit (Router::limit), as each post here is a new try
    send_from(fd, in::FORUM_POST, b);
}

void ints_to(int fd, uint16_t header, std::initializer_list<int32_t> v) {
    std::vector<uint8_t> b;
    for (int32_t x : v) put_i32(b, x);
    fake::now_us += core::US_PER_S;  // past the packet's limit (Router::limit)
    send_from(fd, header, b);
}

// A group with a forum: owner its owner, member in it, posting open to members.
Group& club(User& owner, User& member) {
    Group& g = g_hotel.groups.create();
    g.name = "club";
    g.owner_id = owner.id;
    g.forum = true;
    g.post_threads = ForumAccess::Members;
    g.post_messages = ForumAccess::Members;
    const int64_t now = core::now_us() / core::US_PER_S;
    hotel::set_member(g_hotel, g, owner.id, GroupRank::Owner, now);
    hotel::set_member(g_hotel, g, member.id, GroupRank::Member, now);
    return g;
}

void posting() {
    User* ann = online(100, "ann");
    User* ben = online(101, "ben");
    User* cat = online(102, "cat");
    if (!ann || !ben || !cat) return end({100, 101, 102});
    Group& g = club(*ann, *ben);

    post(102, g.id, 0, "an outsider's thread", LONG);  // not in the group
    CHECK(error_to(102) == 403);
    post(101, g.id, 0, "short", LONG);  // a subject under 10 characters
    CHECK(error_to(101) == 400);
    post(101, g.id, 0, "a fine subject", "too short");
    CHECK(error_to(101) == 400);
    const int32_t before = forums_of(*ben).posts;
    post(101, g.id, 0, "a fine subject", LONG);
    CHECK(sent_with(101, hotel::packets::out::GROUP_FORUM_POST_THREAD) != nullptr);
    CHECK(forums_of(*ben).posts == before + 1);
    const auto threads = g_hotel.forums.threads_of(g.id);
    CHECK(threads.size() == 1);
    if (threads.empty()) return end({100, 101, 102});
    const int32_t thread = threads[0]->id;

    post(100, g.id, thread, "", LONG);
    CHECK(sent_with(100, hotel::packets::out::GROUP_FORUM_POST) != nullptr);
    CHECK(threads[0]->posts.size() == 2 && threads[0]->posts[1].index == 1);
    post(101, g.id, thread + 1000, "", LONG);
    CHECK(error_to(101) == 404);

    // Locked: replies from its admins only.
    std::vector<uint8_t> b;
    put_i32(b, g.id);
    put_i32(b, thread);
    b.push_back(0);
    b.push_back(1);
    send_from(101, in::FORUM_UPDATE_THREAD, b);  // a member may not, mod_forum being Admins
    CHECK(error_to(101) == 403 && !threads[0]->locked);
    send_from(100, in::FORUM_UPDATE_THREAD, b);
    CHECK(threads[0]->locked && bubble_to(100) == "forums.thread.locked");
    post(101, g.id, thread, "", LONG);
    CHECK(error_to(101) == 403);
    post(100, g.id, thread, "", LONG);
    CHECK(error_to(100) == 0 && threads[0]->posts.size() == 3);

    g_hotel.groups.remove(g.id);  // published as GroupChanged: the forum goes with it
    CHECK(!g_hotel.forums.find(thread));
    end({100, 101, 102});
}

void moderating() {
    User* ann = online(100, "ann");
    User* ben = online(101, "ben");
    if (!ann || !ben) return end({100, 101});
    Group& g = club(*ann, *ben);
    post(101, g.id, 0, "a fine subject", LONG);
    const auto threads = g_hotel.forums.threads_of(g.id);
    CHECK(!threads.empty());
    if (threads.empty()) return end({100, 101});
    const ForumThread& t = *threads[0];

    ints_to(101, in::FORUM_MODERATE_POST, {g.id, t.id, t.posts[0].id, 10});  // a member may not hide posts
    CHECK(error_to(101) == 403 && t.posts[0].state == ForumState::Open);
    ints_to(100, in::FORUM_MODERATE_POST, {g.id, t.id, t.posts[0].id, 10});
    CHECK(t.posts[0].state == ForumState::HiddenByStaff && t.posts[0].admin_id == ann->id);
    CHECK(bubble_to(100) == "forums.message.hidden");
    ints_to(100, in::FORUM_MODERATE_POST, {g.id, t.id, t.posts[0].id, 20});  // as admins: for staff only
    CHECK(error_to(100) == 403);

    ints_to(100, in::FORUM_MODERATE_THREAD, {g.id, t.id, 20});
    CHECK(t.state == ForumState::HiddenByAdmin && bubble_to(100) == "forums.thread.hidden");
    ints_to(101, in::FORUM_POSTS, {g.id, t.id, 0, 20});  // hidden from members
    CHECK(bubble_to(101) == "forums.error.access_denied");
    CHECK(!sent_with(101, hotel::packets::out::GROUP_FORUM_THREAD_MESSAGES));
    ints_to(100, in::FORUM_POSTS, {g.id, t.id, 0, 20});
    CHECK(sent_with(100, hotel::packets::out::GROUP_FORUM_THREAD_MESSAGES) != nullptr);

    // The settings: the owner's alone.
    ints_to(101, in::FORUM_SETTINGS, {g.id, 1, 1, 1, 3});
    CHECK(error_to(101) == 403 && g.mod_forum == ForumAccess::Admins);
    ints_to(100, in::FORUM_SETTINGS, {g.id, 1, 1, 1, 3});
    CHECK(g.read_forum == ForumAccess::Members && g.mod_forum == ForumAccess::Owner);
    CHECK(bubble_to(100) == "forums.forum_settings_updated" && sent_with(100, hotel::packets::out::GROUP_FORUM_DATA));
    ints_to(100, in::FORUM_SETTINGS, {g.id, 1, 1, 1, 9});
    CHECK(error_to(100) == 400);

    g_hotel.groups.remove(g.id);  // published as GroupChanged: the forum goes with it
    end({100, 101});
}

// The forums take no more than they may hold; a full one refuses rather than dropping what it has.
void limits() {
    hotel::ForumStore store;
    for (size_t i = 0; i < core::MAX_FORUM_THREADS; i++) CHECK(store.start(1, 1, "a fine subject", LONG, 0) != nullptr);
    CHECK(store.start(1, 1, "a fine subject", LONG, 0) == nullptr);
    CHECK(store.threads_of(1).size() == core::MAX_FORUM_THREADS);

    hotel::ForumStore posts;
    ForumThread* t = posts.start(1, 1, "a fine subject", LONG, 0);
    CHECK(t != nullptr);
    if (!t) return;
    for (size_t i = 1; i < core::MAX_FORUM_POSTS; i++) CHECK(posts.reply(*t, 1, LONG, 0) != nullptr);
    CHECK(posts.reply(*t, 1, LONG, 0) == nullptr && t->posts.size() == core::MAX_FORUM_POSTS);
    posts.remove_group(1);
    CHECK(posts.threads_of(1).empty() && posts.start(1, 1, "a fine subject", LONG, 0) != nullptr);
}

void records() {
    hotel::ForumStore store;
    ForumThread* t = store.start(5, 7, "a fine subject", LONG, 1000);
    CHECK(t != nullptr);
    if (!t) return;
    t->pinned = true;
    t->state = ForumState::HiddenByAdmin;
    t->admin_id = 8;
    t->admin_at_s = 1200;
    store.reply(*t, 9, "a second message", 1100);
    t->posts[1].state = ForumState::HiddenByStaff;
    store.viewed(5, 7, 1300);

    hotel::ForumStore back;
    cJSON* o = cJSON_CreateObject();
    hotel::thread_to_record(*t, o);
    ForumThread* bt = back.restore_thread(t->id);
    CHECK(bt != nullptr);
    if (!bt) return cJSON_Delete(o);
    hotel::thread_from_record(o, *bt);
    cJSON_Delete(o);
    CHECK(bt->group_id == 5 && bt->opener_id == 7 && bt->subject == "a fine subject" && bt->pinned && !bt->locked);
    CHECK(bt->state == ForumState::HiddenByAdmin && bt->admin_id == 8 && bt->admin_at_s == 1200);
    CHECK(bt->created_s == 1000 && bt->updated_s == 1100);
    for (size_t i : {1u, 0u}) {  // out of order: loaded() sorts them
        cJSON* p = cJSON_CreateObject();
        hotel::post_to_record(t->posts[i], p);
        hotel::ForumPost* bp = back.restore_post(t->posts[i].id, t->id);
        CHECK(bp != nullptr);
        if (bp) hotel::post_from_record(p, *bp);
        cJSON_Delete(p);
    }
    CHECK(back.restore_post(9999, t->id + 1) == nullptr);  // its thread not there
    back.loaded();
    CHECK(bt->posts.size() == 2 && bt->posts[0].message == LONG && bt->posts[1].user_id == 9);
    CHECK(bt->posts[1].state == ForumState::HiddenByStaff && bt->posts[1].index == 1 && bt->posts[1].created_s == 1100);
    CHECK(back.find_post(t->posts[1].id) == &bt->posts[1]);

    cJSON* v = cJSON_CreateObject();
    hotel::views_to_record(*store.views_of(5), v);
    hotel::ForumViews* bv = back.restore_views(5);
    if (bv) hotel::views_from_record(v, *bv);
    cJSON_Delete(v);
    CHECK(back.last_view(5, 7) == 1300 && back.views_since(5, 1299) == 1 && back.views_since(5, 1300) == 0);

    User* u = online(100, "ivy");
    if (!u) return end({100});
    forums_of(*u).posts = 12;
    cJSON* rec = cJSON_CreateObject();
    g_hotel.events.publish(g_hotel, hotel::UserSaving{*u, rec});
    forums_of(*u) = {};
    g_hotel.events.publish(g_hotel, hotel::UserLoading{*u, rec});
    cJSON_Delete(rec);
    CHECK(forums_of(*u).posts == 12);
    end({100});
}

}  // namespace

int main() {
    return run_tests({{"posting", posting}, {"moderating", moderating}, {"limits", limits}, {"records", records}});
}
