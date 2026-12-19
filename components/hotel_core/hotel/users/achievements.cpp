#include "hotel/users/achievements.hpp"

#include <algorithm>
#include <memory>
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

// The lists, built from a reading of every achievement a batch at a time (AchievementStore::ListReading). A reading begins with the
// lists waiting for one, asks Redis for a batch (HSCAN achievements <cursor> COUNT ACHIEVEMENTS_BATCH), writes it into every list
// waiting and asks for the next, until the cursor comes back 0; then each list is sent, and the lists asked for meanwhile begin
// the next reading. Redis unavailable, or its queue full, ends it there, and the lists go out empty.

void read_batch(Hotel& h);

// Appends what write does, measured first, to entries.
template <class Write>
void append_written(AchievementStore::Entries& entries, Revision revision, Write write) {
    Writer m = Writer::measuring(revision);
    write(m);
    std::vector<uint8_t> one(m.size());
    Writer w{one, revision};
    write(w);
    std::span<const uint8_t> rest = one;
    while (!rest.empty()) {
        if (entries.empty() || entries.back().size() == AchievementStore::ENTRY_CHUNK) {
            entries.emplace_back();
            entries.back().reserve(AchievementStore::ENTRY_CHUNK);
        }
        std::vector<uint8_t>& chunk = entries.back();
        const size_t n = std::min(rest.size(), AchievementStore::ENTRY_CHUNK - chunk.size());
        chunk.insert(chunk.end(), rest.begin(), rest.begin() + long(n));
        rest = rest.subspan(n);
    }
}

void begin_reading(Hotel& h) {
    AchievementStore::ListReading& r = h.achievements.lists;
    r.on = true;
    r.begun = false;
    r.number++;
    r.cursor = "0";
    r.ids.clear();
    r.count = 0;
    for (AchievementStore::Entries& entries : r.inventory) entries.clear();
    read_batch(h);
}

// A reading's lists, being sent one a turn: each list is a copy of the entries in its connection's outbox until flushed, so lists
// sent at once would all be held at once (on the board, 13 KB each, for as many as logged in together). The flush a list posts
// runs before the next list's turn.
struct Delivery {
    std::vector<AchievementStore::ListWaiting> waiting;
    std::array<AchievementStore::Entries, REVISIONS> inventory;
    int32_t count = 0;
    bool ok = false;
    size_t next = 0;
};

void deliver(Hotel& h, const std::shared_ptr<Delivery>& d) {
    while (d->next < d->waiting.size()) {
        AchievementStore::ListWaiting& w = d->waiting[d->next++];
        User* u = h.users.find(UserRef{w.user_id});
        if (!u) continue;
        const bool window = w.kind == AchievementStore::ListKind::Window;
        const AchievementStore::Entries none;
        const AchievementStore::Entries& entries = !d->ok ? none : window ? w.entries : d->inventory[size_t(w.revision)];
        const uint16_t header = window ? packets::out::ACHIEVEMENT_LIST : packets::out::INVENTORY_ACHIEVEMENTS;
        Connection* c = connection_of(*u);
        // A connection whose revision changed since cannot take entries written for the old one: it gets the list empty.
        const bool same = c && c->revision == w.revision;
        if (c && !send(*c, WrittenAchievementsComposer{header, same ? d->count : 0, same ? std::span(entries) : std::span(none)}))
            LOGW(TAG, "%s for user %ld does not fit", window ? "AchievementList" : "InventoryAchievements", long(u->id));
        w.entries = {};
        if (w.done) w.done(h, *u);
        if (d->next < d->waiting.size() && platform::post([&h, d] { deliver(h, d); })) return;  // else the next now
    }
}

// Sends the lists of the reading that has ended (ok false: they go out empty), and begins the next for those asked for meanwhile.
void end_reading(Hotel& h, bool ok) {
    AchievementStore::ListReading& r = h.achievements.lists;
    if (ok) h.achievements.forget_unseen(r.number);
    auto d = std::make_shared<Delivery>();
    d->waiting = std::exchange(r.waiting, {});
    d->inventory = std::exchange(r.inventory, {});
    d->count = ok ? r.count : 0;
    d->ok = ok;
    r.on = false;
    if (!r.next.empty()) {
        r.waiting = std::exchange(r.next, {});
        begin_reading(h);
    }
    deliver(h, d);
}

// A batch has come (r nullptr: the Redis queue was full): written into every list waiting, then the next asked for.
void on_batch(Hotel& h, core::redis::Result* res) {
    AchievementStore::ListReading& r = h.achievements.lists;
    if (!res || !res->ok) {
        LOGW(TAG, "%s: empty achievement lists for %u user(s)", res ? "Redis unavailable" : "Redis queue full", unsigned(r.waiting.size()));
        return end_reading(h, false);
    }
    // [cursor, [name, value, ...]]
    const core::resp::Reply& reply = res->replies[0];
    std::vector<Achievement> batch;
    if (reply.type != core::resp::Reply::Type::Array || reply.items.size() != 2 || !reply.items[0].is_bulk() ||
        !read_achievements(reply.items[1], batch)) {
        LOGW(TAG, "the achievements key is not a hash");
        return end_reading(h, false);
    }
    r.begun = true;
    std::erase_if(batch, [&r](const Achievement& a) { return std::ranges::find(r.ids, a.id) != r.ids.end(); });
    for (const Achievement& a : batch) r.ids.push_back(a.id);
    r.count += int32_t(batch.size());
    h.achievements.remember_some(batch, r.number);
    std::array<bool, REVISIONS> inventory_wanted{};
    for (AchievementStore::ListWaiting& w : r.waiting) {
        if (w.kind == AchievementStore::ListKind::Inventory) {
            inventory_wanted[size_t(w.revision)] = true;
            continue;
        }
        const User* u = h.users.find(UserRef{w.user_id});
        if (!u) continue;  // gone: nothing is sent
        for (const Achievement& a : batch)
            append_written(w.entries, w.revision, [&](Writer& out) { write_listed_achievement(out, *u, a); });
    }
    for (size_t rev = 0; rev < REVISIONS; rev++) {
        if (!inventory_wanted[rev]) continue;
        for (const Achievement& a : batch)
            append_written(r.inventory[rev], Revision(rev), [&](Writer& out) { write_inventory_achievement(out, a); });
    }
    r.cursor = reply.items[0].str;
    if (r.cursor == "0") return end_reading(h, true);
    read_batch(h);
}

void read_batch(Hotel& h) {
    AchievementStore::ListReading& r = h.achievements.lists;
    std::vector<core::redis::Command> commands;
    commands.push_back({"HSCAN", "achievements", r.cursor, "COUNT", std::to_string(core::ACHIEVEMENTS_BATCH)});
    if (!core::redis::query(std::move(commands), [&h](core::redis::Result& res) { on_batch(h, &res); })) on_batch(h, nullptr);
}

// The list of this kind for the user, built from the reading of every achievement that has not begun yet, then done. A user may
// have MAX_QUERIES_PER_USER lists waiting, as queries: past that the list is sent empty at once. Neither is sent when they have been
// removed by then, and the list is not sent when they have gone offline.
void ask_for_list(Hotel& h, User& user, AchievementStore::ListKind kind, Done done) {
    AchievementStore::ListReading& r = h.achievements.lists;
    const auto mine = [&user](const AchievementStore::ListWaiting& w) { return w.user_id == user.id; };
    const size_t waiting = size_t(std::ranges::count_if(r.waiting, mine) + std::ranges::count_if(r.next, mine));
    const bool window = kind == AchievementStore::ListKind::Window;
    if (waiting >= MAX_QUERIES_PER_USER) {
        LOGW(TAG, "%u lists waiting for user %ld: an empty one", unsigned(waiting), long(user.id));
        if (Connection* c = connection_of(user))
            send(*c, WrittenAchievementsComposer{window ? packets::out::ACHIEVEMENT_LIST : packets::out::INVENTORY_ACHIEVEMENTS, 0, {}});
        if (done) done(h, user);
        return;
    }
    const Connection* c = connection_of(user);
    AchievementStore::ListWaiting w{.user_id = user.id, .kind = kind, .revision = c ? c->revision : Revision::Nitro, .entries = {},
                                    .done = std::move(done)};
    if (!r.on) {
        r.waiting.push_back(std::move(w));
        begin_reading(h);
    } else {
        (r.begun ? r.next : r.waiting).push_back(std::move(w));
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
    ask_for_list(h, user, AchievementStore::ListKind::Inventory, std::move(done));
}

void send_achievement_list(Hotel& h, User& user) { ask_for_list(h, user, AchievementStore::ListKind::Window, {}); }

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

void AchievementStore::remember_some(std::span<const Achievement> batch, uint32_t scan) {
    for (const Achievement& a : batch) {
        const auto it = entries_.find(a.name);
        if (it == entries_.end()) continue;
        set(it->first, &a);
        it->second.seen_in = scan;
    }
}

void AchievementStore::forget_unseen(uint32_t scan) {
    for (auto& [name, entry] : entries_)
        if (entry.seen_in != scan) set(name, nullptr);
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
