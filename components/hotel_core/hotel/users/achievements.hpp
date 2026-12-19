// Achievement definitions live in Redis, loaded from the database's achievements table by scripts/load_achievements.py:
//   achievements   hash name -> "id|category|level:progress:reward_amount:reward_type:points,..."
// id is the achievement's (Arcturus's: its first row's), category is lower case, and the levels are in ascending order; progress is
// progress_needed. InventoryAchievements (every login) and AchievementList (when the client asks) are both built from it, a few
// achievements at a time (AchievementStore::ListReading).
#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/redis.hpp"
#include "core/resp.hpp"
#include "hotel/protocol/revision.hpp"

namespace hotel {

struct Hotel;
struct User;

struct AchievementLevel {
    int32_t level = 0;
    int32_t progress = 0;  // progress_needed
    int32_t reward_amount = 0;
    int32_t reward_type = 0;
    int32_t points = 0;
};

// One achievement, as views into a Redis reply: valid while the reply is.
struct Achievement {
    int32_t id = 0;
    std::string_view name;
    std::string_view category;
    std::string_view levels;  // "level:progress:reward_amount:reward_type:points,...", well-formed
};

namespace detail {
// The int32 before sep (or the end of s), taken off s.
inline bool take_int(std::string_view& s, char sep, int32_t& out) {
    const size_t end = s.find(sep);
    const std::string_view part = s.substr(0, end);
    const auto [ptr, ec] = std::from_chars(part.data(), part.data() + part.size(), out);
    if (ec != std::errc{} || ptr != part.data() + part.size()) return false;
    s = end == std::string_view::npos ? std::string_view{} : s.substr(end + 1);
    return true;
}
}  // namespace detail

// Calls fn(const AchievementLevel&) for each level, in order. The number of levels, or -1 when levels is not well-formed (then fn may
// have been called for the levels before the fault).
template <class Fn>
int for_each_level(std::string_view levels, Fn&& fn) {
    int n = 0;
    while (!levels.empty()) {
        const size_t comma = levels.find(',');
        std::string_view f = levels.substr(0, comma);
        AchievementLevel l;
        if (!detail::take_int(f, ':', l.level) || !detail::take_int(f, ':', l.progress) || !detail::take_int(f, ':', l.reward_amount) ||
            !detail::take_int(f, ':', l.reward_type) || !detail::take_int(f, ':', l.points) || !f.empty())
            return -1;
        fn(l);
        n++;
        if (comma == std::string_view::npos) break;
        levels = levels.substr(comma + 1);
        if (levels.empty()) return -1;  // a trailing comma
    }
    return n;
}

// One hash entry: false when value is not "id|category|levels" with at least one well-formed level.
inline bool parse_achievement(std::string_view name, std::string_view value, Achievement& out) {
    const size_t bar1 = value.find('|');
    const size_t bar2 = bar1 == std::string_view::npos ? bar1 : value.find('|', bar1 + 1);
    if (name.empty() || bar2 == std::string_view::npos) return false;
    std::string_view id = value.substr(0, bar1);
    Achievement a{.name = name, .category = value.substr(bar1 + 1, bar2 - bar1 - 1), .levels = value.substr(bar2 + 1)};
    if (!detail::take_int(id, '|', a.id) || a.category.empty() || for_each_level(a.levels, [](const AchievementLevel&) {}) < 1)
        return false;
    out = a;
    return true;
}

// The achievements in HGETALL achievements' reply, or in a batch of HSCAN's. Entries that are not well-formed are left out. False
// when the reply is not an array of name, value pairs.
inline bool read_achievements(const core::resp::Reply& reply, std::vector<Achievement>& out) {
    if (reply.type != core::resp::Reply::Type::Array || reply.items.size() % 2 != 0) return false;
    for (size_t i = 0; i < reply.items.size(); i += 2) {
        const auto& name = reply.items[i];
        const auto& value = reply.items[i + 1];
        Achievement a;
        if (name.is_bulk() && value.is_bulk() && parse_achievement(name.str, value.str, a)) out.push_back(a);
    }
    return true;
}

// How much a progress adds, worked out once the achievement is there (from the user's progress in it, say): nothing when nullopt.
using AchievementAmount = std::function<std::optional<int32_t>(const Achievement&, const User&)>;

// The achievements the hotel progresses, kept in memory as Arcturus keeps all of them, so progress is made at once, in Arcturus's order
// among the packets around it. Only those asked for are kept (keep, or progressed once): the rest are many, and only the lists
// (InventoryAchievements, AchievementList) need them, from Redis. What is kept is refreshed from every reply the lists are built
// from; an achievement the hotel has no row for is remembered as missing.
class AchievementStore {
public:
    // The achievement while kept and there: views into the store, valid until it is next refreshed.
    std::optional<Achievement> find(std::string_view name) const;
    // Whether the store knows of the name: kept, and either there or known to be missing.
    bool known(std::string_view name) const;

    // Keeps these (until then unknown), filled in by the next remember or fetch.
    void keep(std::span<const std::string_view> names);
    // Refreshes what is kept from a reading of every achievement (numbered scan), a batch at a time: remember_some refreshes those kept
    // among the batch, and once the reading has ended forget_unseen marks those kept that none of its batches had as missing.
    void remember_some(std::span<const Achievement> batch, uint32_t scan);
    void forget_unseen(uint32_t scan);
    // Looks the name up in Redis and keeps it, then done(ok) on the game thread: ok is false when Redis could not be reached (then the
    // name stays unknown). False, without calling done, when the Redis queue is full.
    bool fetch(std::string name, std::function<void(bool ok)> done);

    size_t kept() const { return entries_.size(); }

    // Each user's progress waiting for an achievement to be looked up, in the order it was made, so that it is made in that order
    // (progress_achievement_named): what comes after one being looked up waits behind it, known or not.
    struct Waiting {
        std::string name;
        AchievementAmount amount;
    };
    struct WaitingFor {
        std::deque<Waiting> queue;
        bool busy = false;  // being worked through, or a lookup for its first is under way
    };
    std::map<int32_t, WaitingFor> waiting;

    // The lists (InventoryAchievements, AchievementList) are built from a reading of every achievement, ACHIEVEMENTS_BATCH at a time
    // (HSCAN), each batch written into them as it comes and dropped: on the board every achievement at once is some 60 KB, a reply
    // and the parse of it, and a login's list is 13. Lists asked for before a reading's first batch share it, so logins at once read
    // the achievements once; those asked for later wait for the next reading.
    enum class ListKind : uint8_t { Inventory, Window };
    // A list's entries as they are written, in chunks of ENTRY_CHUNK bytes: growing one never copies, as a vector doubling would,
    // holding the old and the new at once.
    static constexpr size_t ENTRY_CHUNK = 1024;
    using Entries = std::vector<std::vector<uint8_t>>;
    struct ListWaiting {
        int32_t user_id = 0;
        ListKind kind = ListKind::Inventory;
        Revision revision = Revision::Nitro;  // its connection's, when asked for
        Entries entries;                      // a window's, with the user's progress: an inventory list's are the reading's
        std::function<void(Hotel&, User&)> done;
    };
    struct ListReading {
        bool on = false;     // under way
        bool begun = false;  // its first batch has come
        uint32_t number = 0;
        std::string cursor;
        std::vector<int32_t> ids;  // the achievements written so far: HSCAN may give one twice
        int32_t count = 0;
        std::array<Entries, REVISIONS> inventory;  // InventoryAchievements' entries, by revision, while one waits for it
        std::vector<ListWaiting> waiting;          // built from this reading
        std::vector<ListWaiting> next;             // asked for once it had begun
    };
    ListReading lists;

private:
    struct Entry {
        enum class State : uint8_t { Unknown, There, Missing } state = State::Unknown;
        int32_t id = 0;
        uint32_t seen_in = 0;  // the last reading of every achievement that had it
        std::string category, levels;
    };
    void set(const std::string& name, const Achievement* a);
    std::map<std::string, Entry, std::less<>> entries_;
};

// Where a user stands in one achievement, worked out as Arcturus does (Achievement.getLevelForProgress, getNextLevel and
// AchievementManager.hasAchieved).
struct AchievementState {
    std::optional<AchievementLevel> current;  // the highest level the progress reaches; none at progress 0 or less
    std::optional<AchievementLevel> next;     // the level numbered one above current (or level 1)
    int level_count = 0;
    bool achieved = false;  // the last level is reached
};

// progress is the user's, -1 when they have none.
inline AchievementState achievement_state(const Achievement& a, int32_t progress) {
    AchievementState s;
    s.level_count = for_each_level(a.levels, [&](const AchievementLevel& l) {
        if (progress > 0 && progress >= l.progress && (!s.current || l.level > s.current->level)) s.current = l;
    });
    const int32_t next_level = (s.current ? s.current->level : 0) + 1;
    bool has_above = false;
    for_each_level(a.levels, [&](const AchievementLevel& l) {
        if (l.level == next_level && !s.next) s.next = l;
        if (s.current && l.level == s.current->level + 1) has_above = true;
    });
    s.achieved = progress != -1 && s.current && !has_above;
    return s;
}

// The name the client gets in InventoryAchievements: without an "ACH_" prefix, when there is one.
constexpr std::string_view badge_name(std::string_view name) { return name.starts_with("ACH_") ? name.substr(4) : name; }


// The same for AchievementList, with the user's progress: the answer to RequestAchievements.
void send_achievement_list(Hotel& h, User& user);

enum class Progressed {
    Progress,     // progress added, no new level: AchievementProgress sent
    LevelUp,      // a new level: badge, score and reward given, and the client told
    AlreadyDone,  // the last level was already reached: nothing changed
};

// Adds amount to the user's progress in the achievement, as Arcturus's AchievementManager.progressAchievement, and tells their client
// when online. On a new level: the badge of the level before is renamed to the new level's, or the new one is given; the level's
// points go to the achievement score, and its reward to the user's currency, and the room the user is in sees the new score.
// (Arcturus also shows a worn badge's new level in the room: badges are not worn here yet.)
Progressed progress_achievement(Hotel& h, User& user, const Achievement& a, int32_t amount);

// amount, even 0 (which still tells the client the progress).
AchievementAmount by(int32_t amount);
// Up to total: the difference, when the user's progress is below it.
AchievementAmount up_to(int32_t total);

// The same, by the achievement's name: as Arcturus's progressAchievement(habbo, getAchievement(name)). At once when the hotel's
// AchievementStore knows the name, otherwise once Redis has answered (the user looked up again then). Nothing happens when the hotel
// has no such achievement, or Redis cannot be reached (logged).
void progress_achievement_named(Hotel& h, User& user, std::string_view name, AchievementAmount amount);
inline void progress_achievement_named(Hotel& h, User& user, std::string_view name, int32_t amount) {
    progress_achievement_named(h, user, name, by(amount));
}

// While something the user did earlier still has achievements to progress once Redis answers (their login's), later progress waits
// (hold); release makes first's progress, then what waited, in order.
void hold_achievements(Hotel& h, const User& user);
void release_achievements(Hotel& h, User& user, const std::function<void()>& first);

// Arcturus's progressAchievement(int userId, ...): at once for a user online, otherwise kept for when their client next names them
// (User::achievement_queue).
void progress_achievement_later(Hotel& h, User& user, std::string_view name, int32_t amount);

// Sends InventoryAchievements to the user's connection once Redis has answered, and refreshes the hotel's AchievementStore from the
// same reply; then done, when given. When Redis cannot be reached, or its queue is full, it is sent empty (logged), and done runs all
// the same. Nothing is sent, or done, when the user has gone by then (offline, nothing is sent).
void send_inventory_achievements(Hotel& h, User& user, std::function<void(Hotel&, User&)> done = {});

}  // namespace hotel
