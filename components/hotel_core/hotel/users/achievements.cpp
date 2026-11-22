#include "hotel/users/achievements.hpp"

#include "core/redis.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {
const char* TAG = "achievements";

// Asks Redis for every achievement, then calls send(connection, achievements) on the game thread, or with none when Redis cannot be
// reached or its queue is full (logged). Not called when the user has gone offline, or been removed, by then. what names the packet
// in the logs.
template <class Send>
void with_achievements(Hotel& h, User& user, const char* what, Send send_fn) {
    auto deliver = [what, send_fn](User& user, std::span<const Achievement> achievements) {
        Connection* c = connection_of(user);
        if (c && !send_fn(*c, user, achievements)) LOGW(TAG, "%s for user %ld does not fit", what, long(user.id));
    };
    const bool queued = query_for(h, user, {{"HGETALL", "achievements"}}, [what, deliver](Hotel&, User& user, core::redis::Result& r) {
        if (!r.ok) {
            LOGW(TAG, "Redis unavailable: empty %s for user %ld", what, long(user.id));
            return deliver(user, {});
        }
        std::vector<Achievement> achievements;
        if (!read_achievements(r.replies[0], achievements)) LOGW(TAG, "the achievements key is not a hash");
        deliver(user, achievements);
    });
    if (!queued) {
        LOGW(TAG, "Redis queue full: empty %s for user %ld", what, long(user.id));
        deliver(user, {});
    }
}
}  // namespace

Progressed progress_achievement(User& user, const Achievement& a, int32_t amount) {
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
    if (badge) {
        user.inventory.badges.rename(*badge, badge_code(new_level->level));
    } else {
        if (user.inventory.badges.find(badge_code(new_level->level))) return Progressed::LevelUp;  // as Arcturus: no score or reward
        badge = &user.inventory.badges.add(badge_code(new_level->level));
        if (c) send(*c, AddUserBadgeComposer{*badge});
    }
    if (c) send(*c, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_BADGE, badge->id});

    user.set_achievement_score(user.achievement_score() + new_level->points);
    if (new_level->reward_amount > 0) {
        const int32_t balance = user.add_currency(new_level->reward_type, new_level->reward_amount);
        if (c) send(*c, UserPointsComposer{balance, new_level->reward_amount, new_level->reward_type});
    }
    return Progressed::LevelUp;
}

void send_inventory_achievements(Hotel& h, User& user) {
    with_achievements(h, user, "InventoryAchievements", [](Connection& c, const User&, std::span<const Achievement> a) {
        return send(c, InventoryAchievementsComposer{a});
    });
}

void send_achievement_list(Hotel& h, User& user) {
    with_achievements(h, user, "AchievementList", [](Connection& c, const User& user, std::span<const Achievement> a) {
        return send(c, AchievementListComposer{user, a});
    });
}

void progress_achievement_named(Hotel& h, User& user, std::string_view name, int32_t amount) {
    const bool queued = query_for(h, user, {{"HGET", "achievements", std::string(name)}},
                                           [name = std::string(name), amount](Hotel&, User& user, core::redis::Result& res) {
                                               if (!res.ok)
                                                   return LOGW(TAG, "Redis unavailable: %s not progressed for user %ld",
                                                               name.c_str(), long(user.id));
                                               Achievement a;
                                               if (!res.replies[0].is_bulk() || !parse_achievement(name, res.replies[0].str, a))
                                                   return;  // not in the database
                                               progress_achievement(user, a, amount);
                                           });
    if (!queued) LOGW(TAG, "Redis queue full: %.*s not progressed for user %ld", int(name.size()), name.data(), long(user.id));
}

}  // namespace hotel
