#include "hotel/forums/forum.hpp"

#include <algorithm>
#include <ranges>

#include "core/config.hpp"

namespace hotel {

const ForumPost* ForumThread::post(int32_t id) const {
    const auto it = std::ranges::find(posts, id, &ForumPost::id);
    return it == posts.end() ? nullptr : &*it;
}

ForumPost* ForumThread::post(int32_t id) {
    const auto it = std::ranges::find(posts, id, &ForumPost::id);
    return it == posts.end() ? nullptr : &*it;
}

bool ForumStore::fits(size_t bytes) const { return posts_ < core::MAX_FORUM_POSTS && text_ + bytes <= core::MAX_FORUM_TEXT; }

ForumThread* ForumStore::start(int32_t group_id, int32_t user_id, std::string subject, std::string message, int64_t now_s) {
    if (threads_.size() >= core::MAX_FORUM_THREADS || !fits(subject.size() + message.size())) return nullptr;
    const int32_t id = next_thread_++;
    ForumThread& t = threads_[id];
    t.id = id;
    t.group_id = group_id;
    t.opener_id = user_id;
    t.created_s = t.updated_s = now_s;
    text_ += subject.size();
    t.subject = std::move(subject);
    reply(t, user_id, std::move(message), now_s);
    t.updated_s = now_s;
    changed(t);
    return &t;
}

ForumPost* ForumStore::reply(ForumThread& t, int32_t user_id, std::string message, int64_t now_s) {
    if (!fits(message.size())) return nullptr;
    ForumPost& p = t.posts.emplace_back();
    p.id = next_post_++;
    p.thread_id = t.id;
    p.index = int32_t(t.posts.size() - 1);
    p.user_id = user_id;
    p.created_s = now_s;
    text_ += message.size();
    p.message = std::move(message);
    posts_++;
    post_thread_[p.id] = t.id;
    t.updated_s = now_s;
    changed(p);
    changed(t);
    return &p;
}

ForumThread* ForumStore::find(int32_t thread_id) {
    const auto it = threads_.find(thread_id);
    return it == threads_.end() ? nullptr : &it->second;
}

const ForumPost* ForumStore::find_post(int32_t post_id) const {
    const auto it = post_thread_.find(post_id);
    if (it == post_thread_.end()) return nullptr;
    const auto t = threads_.find(it->second);
    return t == threads_.end() ? nullptr : t->second.post(post_id);
}

std::vector<const ForumThread*> ForumStore::threads_of(int32_t group_id) const {
    std::vector<const ForumThread*> out;
    for (const ForumThread& t : threads_ | std::views::values)
        if (t.group_id == group_id) out.push_back(&t);
    std::ranges::stable_sort(out, [](const ForumThread* a, const ForumThread* b) {
        if (a->pinned != b->pinned) return a->pinned;
        return a->updated_s > b->updated_s;
    });
    return out;
}

void ForumStore::remove_group(int32_t group_id) {
    for (auto it = threads_.begin(); it != threads_.end();) {
        ForumThread& t = it->second;
        if (t.group_id != group_id) {
            ++it;
            continue;
        }
        const int32_t id = t.id;
        text_ -= t.subject.size();
        std::vector<int32_t> posts;
        for (const ForumPost& p : t.posts) {
            text_ -= p.message.size();
            posts_--;
            post_thread_.erase(p.id);
            posts.push_back(p.id);
        }
        it = threads_.erase(it);
        for (const int32_t p : posts) tell(listeners_.on_post, p);
        tell(listeners_.on_thread, id);
    }
    if (views_.erase(group_id)) tell(listeners_.on_views, group_id);
}

void ForumStore::viewed(int32_t group_id, int32_t user_id, int64_t now_s) {
    ForumViews& v = views_[group_id];
    v.group_id = group_id;
    v.by_user[user_id] = now_s;
    tell(listeners_.on_views, group_id);
}

int64_t ForumStore::last_view(int32_t group_id, int32_t user_id) const {
    const ForumViews* v = views_of(group_id);
    if (!v) return 0;
    const auto it = v->by_user.find(user_id);
    return it == v->by_user.end() ? 0 : it->second;
}

size_t ForumStore::views_since(int32_t group_id, int64_t since_s) const {
    const ForumViews* v = views_of(group_id);
    return v ? size_t(std::ranges::count_if(v->by_user, [since_s](const auto& x) { return x.second > since_s; })) : 0;
}

const ForumViews* ForumStore::views_of(int32_t group_id) const {
    const auto it = views_.find(group_id);
    return it == views_.end() ? nullptr : &it->second;
}

ForumThread* ForumStore::restore_thread(int32_t id) {
    if (id <= 0 || threads_.contains(id)) return nullptr;
    ForumThread& t = threads_[id];
    t.id = id;
    next_thread_ = std::max(next_thread_, id + 1);
    return &t;
}

ForumPost* ForumStore::restore_post(int32_t id, int32_t thread_id) {
    ForumThread* t = find(thread_id);
    if (!t || id <= 0 || post_thread_.contains(id)) return nullptr;
    next_post_ = std::max(next_post_, id + 1);
    post_thread_[id] = t->id;
    ForumPost& p = t->posts.emplace_back();
    p.id = id;
    p.thread_id = t->id;
    return &p;
}

ForumViews* ForumStore::restore_views(int32_t group_id) {
    if (group_id <= 0 || views_.contains(group_id)) return nullptr;
    ForumViews& v = views_[group_id];
    v.group_id = group_id;
    return &v;
}

void ForumStore::loaded() {
    posts_ = text_ = 0;
    for (ForumThread& t : threads_ | std::views::values) {
        std::ranges::stable_sort(t.posts, {}, &ForumPost::index);
        text_ += t.subject.size();
        for (size_t i = 0; i < t.posts.size(); i++) {
            t.posts[i].index = int32_t(i);
            text_ += t.posts[i].message.size();
        }
        posts_ += t.posts.size();
    }
}

}  // namespace hotel
