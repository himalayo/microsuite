#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/clock.hpp"
#include "hotel/common/permissions.hpp"
#include "hotel/common/text.hpp"
#include "hotel/forums/forum.hpp"
#include "hotel/forums/forums.hpp"
#include "hotel/groups/group.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

constexpr int64_t WEEK_S = 7 * 24 * 3600;
constexpr size_t LISTED_FORUMS = 100;  // the most any forum list holds (Arcturus's LIMIT 100)

int64_t now_s() { return core::now_us() / core::US_PER_S; }

int32_t age(int64_t now, int64_t then) { return int32_t(std::clamp<int64_t>(now - then, 0, INT32_MAX)); }

// acc_modtool_ticket_q: Arcturus's staff, in the forums.
bool staff(const User& u) { return u.rank().modtool_ticket_q == Access::Yes; }

bool may(const Group& g, ForumAccess access, const User& u) {
    if (staff(u)) return true;
    switch (access) {
        case ForumAccess::Everyone: return true;
        case ForumAccess::Members: return g.has_member(u.id);
        case ForumAccess::Admins: return g.has_admin(u.id);
        case ForumAccess::Owner: return g.owner_id == u.id;
    }
    return false;
}

// Why u may not, as the client words it: "" when they may.
std::string_view refusal(const Group& g, ForumAccess access, const User& u) {
    if (may(g, access, u)) return "";
    switch (access) {
        case ForumAccess::Members: return "not_member";
        case ForumAccess::Admins: return "not_admin";
        default: return "not_owner";
    }
}

std::string name_of(const Hotel& h, int32_t user_id) {
    const User* u = h.users.find_by_id(user_id);
    return u ? u->username() : std::string();
}

ShownForum shown_forum(const Hotel& h, const Group& g, int64_t now) {
    ShownForum f;
    f.group_id = g.id;
    f.name = g.name;
    f.description = g.description;
    f.badge = g.badge;
    const ForumPost* newest = nullptr;
    for (const ForumThread* t : h.forums.threads_of(g.id)) {
        f.threads++;
        f.posts += int32_t(t->posts.size());
        if (const ForumPost* p = t->last(); p && (!newest || p->created_s >= newest->created_s)) newest = p;
    }
    f.unread = f.posts;
    if (newest) {
        f.last_thread_id = newest->thread_id;
        f.last_user_id = newest->user_id;
        f.last_user_name = name_of(h, newest->user_id);
        f.last_age_s = age(now, newest->created_s);
    }
    return f;
}

ShownForumAccess shown_access(const Group& g, const User& u) {
    ShownForumAccess a;
    a.read = int32_t(g.read_forum);
    a.post = int32_t(g.post_messages);
    a.start = int32_t(g.post_threads);
    a.moderate = int32_t(g.mod_forum);
    a.read_error = refusal(g, g.read_forum, u);
    a.post_error = refusal(g, g.post_messages, u);
    a.start_error = refusal(g, g.post_threads, u);
    a.moderate_error = refusal(g, g.mod_forum, u);
    a.can_change_settings = g.owner_id == u.id;
    a.can_moderate = may(g, g.mod_forum, u);
    return a;
}

void send_forum_data(Hotel& h, Connection& c, const Group& g) {
    send(c, ForumDataComposer{shown_forum(h, g, now_s()), shown_access(g, *c.user)});
}

void send_threads(Hotel& h, Connection& c, const Group& g, int32_t index) {
    const int64_t now = now_s();
    const auto all = h.forums.threads_of(g.id);
    std::vector<ShownThread> page;
    for (size_t i = size_t(std::max<int32_t>(index, 0)); i < all.size() && page.size() < size_t(FORUM_PAGE); i++)
        page.push_back(shown_thread(h, *all[i], now));
    send(c, ForumThreadsComposer{g.id, index, std::move(page)});
}

void alert(Connection& c, std::string_view key) { send(c, BubbleAlertComposer{key, ""}); }

bool refuse(Connection& c, int32_t code) {
    send(c, ConnectionErrorComposer{code});
    return true;
}

bool hidden(ForumState s) { return s == ForumState::HiddenByStaff || s == ForumState::HiddenByAdmin; }

// Who may see what is hidden in the group's forum: its admins and staff.
bool sees_hidden(const Group& g, const User& u) { return g.has_admin(u.id) || staff(u); }

}  // namespace

ShownThread shown_thread(const Hotel& h, const ForumThread& t, int64_t now) {
    ShownThread s;
    s.id = t.id;
    s.opener_id = t.opener_id;
    s.opener_name = name_of(h, t.opener_id);
    s.subject = t.subject;
    s.pinned = t.pinned;
    s.locked = t.locked;
    s.age_s = age(now, t.created_s);
    s.posts = int32_t(t.posts.size());
    if (const ForumPost* p = t.last()) {
        s.last_post_id = p->id;
        s.last_user_id = p->user_id;
        s.last_user_name = name_of(h, p->user_id);
        s.last_age_s = age(now, p->created_s);
    } else {
        s.last_age_s = age(now, t.updated_s);
    }
    s.state = int8_t(t.state);
    s.admin_id = t.admin_id;
    s.admin_name = name_of(h, t.admin_id);
    s.admin_age_s = t.admin_at_s ? age(now, t.admin_at_s) : 0;
    return s;
}

ShownPost shown_post(const Hotel& h, const ForumPost& p, int64_t now) {
    ShownPost s;
    s.id = p.id;
    s.index = p.index;
    s.user_id = p.user_id;
    if (const User* u = h.users.find_by_id(p.user_id)) {
        s.user_name = u->username();
        s.user_look = u->look();
        s.user_posts = forums_of(*u).posts;
    }
    s.age_s = age(now, p.created_s);
    s.message = p.message;
    s.state = int8_t(p.state);
    s.admin_id = p.admin_id;
    s.admin_name = name_of(h, p.admin_id);
    s.admin_age_s = p.admin_at_s ? age(now, p.admin_at_s) : 0;
    return s;
}

// [int32 group]: the forum and what the viewer may do there. A first look in a week counts as a view.
bool on_forum_data(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const Group* g = h.groups.find(id);
    if (!g) return true;
    send_forum_data(h, c, *g);
    const int64_t now = now_s();
    if (h.forums.last_view(g->id, c.user->id) <= now - WEEK_S) h.forums.viewed(g->id, c.user->id, now);
    return true;
}

// [int32 mode][int32 index][int32 amount]: a page of forums. 0: the most active, those anyone may read with threads started this
// week, by their posts; 1: the most viewed this week, of those anyone may read; 2: the forums of the groups one is in. Arcturus keeps
// the first two in a hash set, so their order is its; here it is the list's.
bool on_forum_list(Hotel& h, Connection& c, Reader& r) {
    const int32_t mode = r.i32();
    const int32_t index = r.i32();
    r.i32();
    if (!r.ok()) return false;
    if (mode < 0 || mode > 2) return true;
    const int64_t now = now_s();
    const User& u = *c.user;
    struct Ranked {
        const Group* g;
        int64_t score;
    };
    std::vector<Ranked> ranked;
    if (mode == 2) {
        for (const int32_t id : groups_of(u).ids)
            if (const Group* g = h.groups.find(id); g && g->forum && g->has_member(u.id)) ranked.push_back({g, 0});
    } else {
        for (const Group& g : h.groups.all()) {
            if (g.read_forum != ForumAccess::Everyone) continue;
            int64_t score = 0;
            if (mode == 0) {
                bool recent = false;
                for (const ForumThread* t : h.forums.threads_of(g.id)) {
                    if (t->created_s <= now - WEEK_S) continue;
                    recent = true;
                    score += int64_t(t->posts.size());
                }
                if (!recent) continue;
            } else {
                score = int64_t(h.forums.views_since(g.id, now - WEEK_S));
                if (score == 0) continue;
            }
            ranked.push_back({&g, score});
        }
        std::ranges::stable_sort(ranked, [](const Ranked& a, const Ranked& b) { return a.score > b.score; });
        if (ranked.size() > LISTED_FORUMS) ranked.resize(LISTED_FORUMS);
    }
    std::vector<ShownForum> page;
    for (size_t i = size_t(std::max<int32_t>(index, 0)); i < ranked.size() && page.size() < size_t(FORUM_PAGE); i++)
        page.push_back(shown_forum(h, *ranked[i].g, now));
    send(c, ForumListComposer{mode, int32_t(ranked.size()), index, std::move(page)});
    return true;
}

// [int32 group][int32 index]: the forum and a page of its threads, to those who may read it.
bool on_forum_threads(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t index = r.i32();
    if (!r.ok()) return false;
    const Group* g = h.groups.find(id);
    if (!g) return refuse(c, 404);
    if (!may(*g, g->read_forum, *c.user)) return refuse(c, 403);
    send_forum_data(h, c, *g);
    send_threads(h, c, *g, index);
    return true;
}

// [int32 group][int32 thread][int32 index][int32 amount]: a page of the thread's posts, then the forum. A thread its admins hid is
// for them and staff only.
bool on_forum_posts(Hotel& h, Connection& c, Reader& r) {
    const int32_t group_id = r.i32();
    const int32_t thread_id = r.i32();
    const int32_t index = r.i32();
    const int32_t amount = r.i32();
    if (!r.ok()) return false;
    const Group* g = h.groups.find(group_id);
    const ForumThread* t = h.forums.find(thread_id);
    if (!g || !t || t->group_id != g->id) return refuse(c, 404);
    if (!may(*g, g->read_forum, *c.user)) return refuse(c, 403);
    if (t->state == ForumState::HiddenByAdmin && !sees_hidden(*g, *c.user)) {
        alert(c, "forums.error.access_denied");
        return true;
    }
    const int64_t now = now_s();
    std::vector<ShownPost> page;
    const size_t limit = size_t(std::clamp<int32_t>(amount, 0, FORUM_PAGE));
    for (size_t i = size_t(std::max<int32_t>(index, 0)); i < t->posts.size() && page.size() < limit; i++)
        page.push_back(shown_post(h, t->posts[i], now));
    send(c, ForumPostsComposer{g->id, t->id, index, std::move(page)});
    send_forum_data(h, c, *g);
    return true;
}

// [int32 group][int32 thread][str subject][str message]: thread 0 starts a thread (a subject of 10 to 120 characters), another
// replies to it; a message is 10 to 4000 characters. Who may is the forum's settings; a locked thread takes replies from its
// admins and staff only.
bool on_forum_post(Hotel& h, Connection& c, Reader& r) {
    const int32_t group_id = r.i32();
    const int32_t thread_id = r.i32();
    const std::string_view subject = r.str();
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    const Group* g = h.groups.find(group_id);
    if (!g) return refuse(c, 404);
    const size_t length = text::chars(message);
    const size_t subject_length = text::chars(subject);
    if (length < FORUM_MESSAGE_MIN || length > FORUM_MESSAGE_MAX ||
        (thread_id == 0 && (subject_length < FORUM_SUBJECT_MIN || subject_length > FORUM_SUBJECT_MAX)))
        return refuse(c, 400);
    const int64_t now = now_s();
    if (thread_id == 0) {
        if (!may(*g, g->post_threads, u)) return refuse(c, 403);
        ForumThread* t = h.forums.start(g->id, u.id, std::string(subject), std::string(message), now);
        if (!t) return refuse(c, 500);
        forums_of(u).posts++;
        u.mark_saved();
        send(c, ForumThreadComposer{packets::out::GROUP_FORUM_POST_THREAD, g->id, shown_thread(h, *t, now)});
        return true;
    }
    ForumThread* t = h.forums.find(thread_id);
    if (!t || t->group_id != g->id) return refuse(c, 404);
    if (!may(*g, g->post_messages, u)) return refuse(c, 403);
    if ((t->locked || t->state == ForumState::HiddenByAdmin) && !sees_hidden(*g, u)) return refuse(c, 403);
    ForumPost* p = h.forums.reply(*t, u.id, std::string(message), now);
    if (!p) return refuse(c, 500);
    forums_of(u).posts++;
    u.mark_saved();
    send(c, ForumPostComposer{packets::out::GROUP_FORUM_POST, g->id, t->id, shown_post(h, *p, now)});
    return true;
}

// [int32 group][int32 read][int32 post][int32 start threads][int32 moderate]: the owner's settings, each one of ForumAccess.
bool on_forum_settings(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    int32_t values[4];
    for (int32_t& v : values) v = r.i32();
    if (!r.ok()) return false;
    Group* g = h.groups.find(id);
    if (!g) return refuse(c, 404);
    if (g->owner_id != c.user->id) return refuse(c, 403);
    for (const int32_t v : values)
        if (v < 0 || v > int32_t(ForumAccess::Owner)) return refuse(c, 400);
    g->read_forum = ForumAccess(values[0]);
    g->post_messages = ForumAccess(values[1]);
    g->post_threads = ForumAccess(values[2]);
    g->mod_forum = ForumAccess(values[3]);
    h.groups.changed(*g);
    alert(c, "forums.forum_settings_updated");
    send_forum_data(h, c, *g);
    return true;
}

// [int32 group][int32 thread][bool pinned][bool locked]: for those the forum lets moderate. Arcturus's check refuses the owner
// where only the owner may moderate, and lets in anyone in the group where admins may; here it is the setting. The threads list
// comes again when the pin changed.
bool on_forum_update_thread(Hotel& h, Connection& c, Reader& r) {
    const int32_t group_id = r.i32();
    const int32_t thread_id = r.i32();
    const bool pinned = r.boolean();
    const bool locked = r.boolean();
    if (!r.ok()) return false;
    const Group* g = h.groups.find(group_id);
    ForumThread* t = h.forums.find(thread_id);
    if (!g || !t || t->group_id != g->id) return refuse(c, 404);
    const User& u = *c.user;
    if (!g->has_member(u.id) && !staff(u)) return refuse(c, 401);
    if (!may(*g, g->mod_forum, u)) return refuse(c, 403);
    const bool pin_changed = pinned != t->pinned;
    if (pin_changed) alert(c, pinned ? "forums.thread.pinned" : "forums.thread.unpinned");
    if (locked != t->locked) alert(c, locked ? "forums.thread.locked" : "forums.thread.unlocked");
    t->pinned = pinned;
    t->locked = locked;
    h.forums.changed(*t);
    const int64_t now = now_s();
    send(c, ForumThreadComposer{packets::out::GROUP_FORUM_UPDATE_THREAD, g->id, shown_thread(h, *t, now)});
    if (pin_changed) send_threads(h, c, *g, 0);
    return true;
}

// [int32 group][int32 thread][int32 state]: a thread hidden (10 by staff, 20 by its admins) or shown again (1), by the group's admins
// and staff. They see it again, and the first page of threads.
bool on_forum_moderate_thread(Hotel& h, Connection& c, Reader& r) {
    const int32_t group_id = r.i32();
    const int32_t thread_id = r.i32();
    const int32_t state = r.i32();
    if (!r.ok()) return false;
    const Group* g = h.groups.find(group_id);
    ForumThread* t = h.forums.find(thread_id);
    if (!g || !t || t->group_id != g->id) return refuse(c, 404);
    User& u = *c.user;
    if (!g->has_member(u.id) && !staff(u)) return refuse(c, 401);
    if (!sees_hidden(*g, u)) return refuse(c, 403);
    if (!valid_forum_state(state)) return refuse(c, 400);
    t->state = ForumState(state);
    t->admin_id = u.id;
    t->admin_at_s = now_s();
    h.forums.changed(*t);
    if (hidden(t->state)) alert(c, "forums.thread.hidden");
    else if (t->state == ForumState::Closed) alert(c, "forums.thread.restored");
    const int64_t now = now_s();
    send(c, ForumThreadComposer{packets::out::GROUP_FORUM_POST_THREAD, g->id, shown_thread(h, *t, now)});
    send_threads(h, c, *g, 0);
    return true;
}

// [int32 group][int32 thread][int32 post][int32 state]: a post hidden (10) or shown again (1) by the group's admins and staff; hiding it
// as its admins (20) is for staff only, as Arcturus has it.
bool on_forum_moderate_post(Hotel& h, Connection& c, Reader& r) {
    const int32_t group_id = r.i32();
    const int32_t thread_id = r.i32();
    const int32_t post_id = r.i32();
    const int32_t state = r.i32();
    if (!r.ok()) return false;
    const Group* g = h.groups.find(group_id);
    ForumThread* t = h.forums.find(thread_id);
    if (!g || !t || t->group_id != g->id) return refuse(c, 404);
    ForumPost* p = t->post(post_id);
    if (!p) return refuse(c, 404);
    User& u = *c.user;
    if (!g->has_member(u.id) && !staff(u)) return refuse(c, 401);
    if (!sees_hidden(*g, u)) return refuse(c, 403);
    if (!valid_forum_state(state) || (state == int32_t(ForumState::HiddenByAdmin) && !staff(u))) return refuse(c, 403);
    p->state = ForumState(state);
    p->admin_id = u.id;
    p->admin_at_s = now_s();
    h.forums.changed(*p);
    const int64_t now = now_s();
    send(c, ForumPostComposer{packets::out::GROUP_FORUM_UPDATE_MESSAGE, g->id, t->id, shown_post(h, *p, now)});
    if (hidden(p->state)) alert(c, "forums.message.hidden");
    else if (p->state == ForumState::Closed) alert(c, "forums.message.restored");
    return true;
}

}  // namespace hotel
