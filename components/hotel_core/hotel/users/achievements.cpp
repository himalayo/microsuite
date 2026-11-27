#include "hotel/users/achievements.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/redis.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {
const char* TAG = "achievements";

using Done = std::function<void(Hotel&, User&)>;

// Asks Redis for every achievement, then calls send(connection, achievements) on the game thread, or with none when Redis cannot be
// reached or its queue is full (logged); the hotel's AchievementStore is refreshed from what comes, and done runs after. Not called
// when the user has gone offline, or been removed, by then. what names the packet in the logs.
template <class Send>
void with_achievements(Hotel& h, User& user, const char* what, Send send_fn, Done done) {
    auto deliver = [what, send_fn](User& user, std::span<const Achievement> achievements) {
        Connection* c = connection_of(user);
        if (c && !send_fn(*c, user, achievements)) LOGW(TAG, "%s for user %ld does not fit", what, long(user.id));
    };
    const bool queued = query_for(h, user, {{"HGETALL", "achievements"}}, [what, deliver, done](Hotel& h, User& user, core::redis::Result& r) {
        if (!r.ok) {
            LOGW(TAG, "Redis unavailable: empty %s for user %ld", what, long(user.id));
            deliver(user, {});
        } else {
            std::vector<Achievement> achievements;
            if (read_achievements(r.replies[0], achievements)) h.achievements.remember(achievements);
            else LOGW(TAG, "the achievements key is not a hash");
            deliver(user, achievements);
        }
        if (done) done(h, user);
    });
    if (!queued) {
        LOGW(TAG, "Redis queue full: empty %s for user %ld", what, long(user.id));
        deliver(user, {});
        if (done) done(h, user);
    }
}
}  // namespace

Progressed progress_achievement(Hotel& h, User& user, const Achievement& a, int32_t amount) {
    Connection* c = connection_of(user);
    int32_t current = user.achievement_progress(a.id);
    if (current == -1) {
        current = 0;
        user.set_achievement_progress(a.id, 0);
    }
    const AchievementState before = achievement_state(a, current);
    const std::optional<AchievementLevel>& old_level = before.current;
    if (old_level && old_level->level == before.level_count && current >= old_level->progress) return Progressed::AlreadyDone;

    user.set_achievement_progress(a.id, current + amount);
    h.events.publish(h, AchievementProgressed{user, a.id});
    const std::optional<AchievementLevel> new_level = achievement_state(a, current + amount).current;
    if (!new_level || (old_level && old_level->level == new_level->level && new_level->level < before.level_count)) {
        if (c) send(*c, AchievementProgressComposer{user, a});
        return Progressed::Progress;
    }
    if (c) {
        send(*c, AchievementProgressComposer{user, a});
        send(*c, AchievementUnlockedComposer{a, *new_level});
    }

    auto badge_code = [&a](int32_t level) {
        std::string code = "ACH_";
        code.append(a.name).append(std::to_string(level));
        return code;
    };
    const inventory::Badge* badge = old_level ? user.inventory.badges.find(badge_code(old_level->level)) : nullptr;
    // A new badge goes to the client with id 0: Arcturus has not saved it yet, and only the database gives it its id.
    int32_t told_id = 0;
    if (badge) {
        user.inventory.badges.rename(*badge, badge_code(new_level->level));
        told_id = badge->id;
    } else {
        if (user.inventory.badges.find(badge_code(new_level->level))) return Progressed::LevelUp;  // as Arcturus: no score or reward
        badge = &user.inventory.badges.add(badge_code(new_level->level));
        if (c) send(*c, AddUserBadgeComposer{0, badge->code});
    }
    if (c) send(*c, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_BADGE, told_id});

    user.set_achievement_score(user.achievement_score() + new_level->points);
    if (new_level->reward_amount > 0) {
        const int32_t balance = user.add_currency(new_level->reward_type, new_level->reward_amount);
        if (c) send(*c, UserPointsComposer{balance, new_level->reward_amount, new_level->reward_type});
    }
    h.events.publish(h, AchievementLevelledUp{user, a.id, new_level->level});  // the room shows the new score
    return Progressed::LevelUp;
}

void send_inventory_achievements(Hotel& h, User& user, Done done) {
    with_achievements(
        h, user, "InventoryAchievements",
        [](Connection& c, const User&, std::span<const Achievement> a) { return send(c, InventoryAchievementsComposer{a}); },
        std::move(done));
}

void send_achievement_list(Hotel& h, User& user) {
    with_achievements(
        h, user, "AchievementList",
        [](Connection& c, const User& user, std::span<const Achievement> a) { return send(c, AchievementListComposer{user, a}); },
        {});
}

std::optional<Achievement> AchievementStore::find(std::string_view name) const {
    const auto it = entries_.find(name);
    if (it == entries_.end() || it->second.state != Entry::State::There) return std::nullopt;
    return Achievement{.id = it->second.id, .name = it->first, .category = it->second.category, .levels = it->second.levels};
}

bool AchievementStore::known(std::string_view name) const {
    const auto it = entries_.find(name);
    return it != entries_.end() && it->second.state != Entry::State::Unknown;
}

void AchievementStore::keep(std::span<const std::string_view> names) {
    for (const std::string_view name : names) entries_.try_emplace(std::string(name));
}

void AchievementStore::set(const std::string& name, const Achievement* a) {
    Entry& e = entries_[name];
    if (!a) {
        e = {.state = Entry::State::Missing};
        return;
    }
    e.state = Entry::State::There;
    e.id = a->id;
    e.category.assign(a->category);
    e.levels.assign(a->levels);
}

void AchievementStore::remember(std::span<const Achievement> all) {
    for (auto& [name, entry] : entries_) {
        const auto it = std::ranges::find(all, std::string_view(name), &Achievement::name);
        set(name, it != all.end() ? &*it : nullptr);
    }
}

bool AchievementStore::fetch(std::string name, std::function<void(bool ok)> done) {
    std::vector<core::redis::Command> commands;
    commands.push_back({"HGET", "achievements", name});
    return core::redis::query(std::move(commands), [this, name, done = std::move(done)](core::redis::Result& r) {
        if (r.ok) {
            Achievement a;
            const bool there = r.replies[0].is_bulk() && parse_achievement(name, r.replies[0].str, a);
            set(name, there ? &a : nullptr);  // copied out of the reply here
        }
        done(r.ok);
    });
}

AchievementAmount by(int32_t amount) {
    return [amount](const Achievement&, const User&) { return std::optional(amount); };
}

AchievementAmount up_to(int32_t total) {
    return [total](const Achievement& a, const User& u) -> std::optional<int32_t> {
        const int32_t n = total - u.achievement_progress(a.id);
        return n > 0 ? std::optional(n) : std::nullopt;
    };
}

namespace {

void progress_now(Hotel& h, User& user, std::string_view name, const AchievementAmount& amount) {
    const std::optional<Achievement> a = h.achievements.find(name);
    if (!a) return;  // not in the database
    if (const std::optional<int32_t> n = amount(*a, user)) progress_achievement(h, user, *a, *n);
}

}  // namespace

namespace {

// Makes the user's waiting progress, in order, while the achievements are known; at the first that is not, looks it up and carries on
// once Redis has answered. A name Redis cannot give is dropped (logged).
void work_through(Hotel& h, UserRef ref, int32_t user_id) {
    AchievementStore& store = h.achievements;
    for (;;) {
        auto it = store.waiting.find(user_id);
        if (it == store.waiting.end()) return;
        User* u = h.users.find(ref);
        if (!u || it->second.queue.empty()) return void(store.waiting.erase(it));
        it->second.busy = true;
        AchievementStore::Waiting& next = it->second.queue.front();
        if (store.known(next.name)) {
            AchievementStore::Waiting w = std::move(next);
            it->second.queue.pop_front();
            progress_now(h, *u, w.name, w.amount);  // which may queue more, behind
            continue;
        }
        const bool queued = store.fetch(next.name, [&h, ref, user_id](bool ok) {
            auto it = h.achievements.waiting.find(user_id);
            if (it == h.achievements.waiting.end() || it->second.queue.empty()) return;
            if (!ok) {
                LOGW(TAG, "Redis unavailable: %s not progressed for user %ld", it->second.queue.front().name.c_str(), long(user_id));
                it->second.queue.pop_front();
            }
            work_through(h, ref, user_id);
        });
        if (queued) return;
        LOGW(TAG, "Redis queue full: %s not progressed for user %ld", next.name.c_str(), long(user_id));
        it->second.queue.pop_front();
    }
}

}  // namespace

void progress_achievement_named(Hotel& h, User& user, std::string_view name, AchievementAmount amount) {
    auto it = h.achievements.waiting.find(user.id);
    if (it == h.achievements.waiting.end() && h.achievements.known(name)) return progress_now(h, user, name, amount);
    AchievementStore::WaitingFor& w = h.achievements.waiting[user.id];
    w.queue.push_back({std::string(name), std::move(amount)});
    if (!w.busy) work_through(h, user.ref(), user.id);
}

void hold_achievements(Hotel& h, const User& user) {
    AchievementStore::WaitingFor& w = h.achievements.waiting[user.id];
    w.queue.clear();  // what a login before this one left, never released
    w.busy = true;
}

void release_achievements(Hotel& h, User& user, const std::function<void()>& first) {
    auto it = h.achievements.waiting.find(user.id);
    std::deque<AchievementStore::Waiting> waited;
    if (it != h.achievements.waiting.end()) {
        waited = std::move(it->second.queue);
        h.achievements.waiting.erase(it);
    }
    first();
    if (waited.empty()) return;
    AchievementStore::WaitingFor& w = h.achievements.waiting[user.id];
    for (AchievementStore::Waiting& x : waited) w.queue.push_back(std::move(x));
    if (!w.busy) work_through(h, user.ref(), user.id);
}

void progress_achievement_later(Hotel& h, User& user, std::string_view name, int32_t amount) {
    if (user.online()) return progress_achievement_named(h, user, name, amount);
    for (auto& [queued, total] : user.achievement_queue)
        if (queued == name) {
            total = int32_t(std::clamp<int64_t>(int64_t(total) + amount, INT32_MIN, INT32_MAX));
            return user.mark_saved();
        }
    if (user.achievement_queue.size() >= 64) return;
    user.achievement_queue.emplace_back(std::string(name), amount);
    user.mark_saved();
}

}  // namespace hotel
