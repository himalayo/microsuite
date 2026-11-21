// Outgoing packets. Each one is a Composer subclass that writes its fields in body().
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <ranges>
#include <span>
#include <string>
#include <string_view>

#include "core/clock.hpp"
#include "core/config.hpp"
#include "hotel/inventory/effects.hpp"
#include "hotel/messenger/friend_graph.hpp"
#include "hotel/navigator/navigator.hpp"
#include "hotel/navigator/state.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/cfh.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

class Composer {
public:
    explicit Composer(uint16_t header) : header_(header) {}
    virtual ~Composer() = default;

    bool compose(Writer& w) const {
        w.begin(header_);
        body(w);
        w.end();
        return w.ok();
    }

protected:
    virtual void body(Writer&) const {}

private:
    uint16_t header_;
};

class SecureLoginOKComposer : public Composer {
public:
    SecureLoginOKComposer() : Composer(packets::out::SECURE_LOGIN_OK) {}
};

class UserHomeRoomComposer : public Composer {
public:
    UserHomeRoomComposer(int32_t home_room, int32_t room_to_enter)
        : Composer(packets::out::USER_HOME_ROOM), home_room_(home_room), room_to_enter_(room_to_enter) {}
protected:
    void body(Writer& w) const override { w.i32(home_room_).i32(room_to_enter_); }
private:
    int32_t home_room_ = -1;
    int32_t room_to_enter_ = 0;
};

class UserEffectsListComposer : public Composer {
public:
    UserEffectsListComposer(std::span<const inventory::UserEffect> effects)
        : Composer(packets::out::USER_EFFECTS_LIST), effects_(effects) {}
protected:
    void body(Writer& w) const override {
        if (effects_.empty()) {
            w.i32(0);
            return;
        }
        w.i32(effects_.size());
        for (const inventory::UserEffect& eff : effects_) {
            w.i32(eff.effect)
                .i32(0)
                .i32(eff.duration > 0 ? eff.duration : std::numeric_limits<int32_t>::max())
                .i32(eff.duration > 0 ? (eff.total - (eff.enabled ? 1 : 0)) : 0);
            if (!eff.enabled && eff.duration > 0)
                w.i32(0);
            else
                w.i32(eff.duration > 0 ? ((core::now_us() / 1000000) - eff.activation_timestamp) + eff.duration : 0);
            w.boolean(eff.duration <= 0);
        }
    }
private:
    std::span<const inventory::UserEffect> effects_;
};

// The figure sets the user may wear, and the names of the clothing they came from.
class UserClothesComposer : public Composer {
public:
    UserClothesComposer(std::span<const int32_t> set_ids, std::span<const std::string> names)
        : Composer(packets::out::USER_CLOTHES), set_ids_(set_ids), names_(names) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(set_ids_.size()));
        for (int32_t id : set_ids_) w.i32(id);
        w.i32(int32_t(names_.size()));
        for (const std::string& name : names_) w.str(name);
    }
private:
    std::span<const int32_t> set_ids_;
    std::span<const std::string> names_;
};

class NewUserIdentityComposer : public Composer {
public:
    NewUserIdentityComposer() : Composer(packets::out::NEW_USER_IDENTITY) {}
protected:
    void body(Writer& w) const override { w.i32(1); }
};

class UserDataComposer : public Composer {
public:
    UserDataComposer(User& usr) : Composer(packets::out::USER_DATA), user_(usr) {}
protected:
    void body(Writer& w) const override {
        w.i32(user_.id)
            .str(user_.username())
            .str(user_.look())
            .str(user_.gender())
            .str(user_.motto())
            .str(user_.username())
            .boolean(false)
            .i32(user_.respect_points_received)
            .i32(user_.respect_points_to_give)
            .i32(user_.pet_respect_points_to_give)
            .boolean(false)
            .str("01-01-1970 00:00:00")
            .boolean(user_.allow_name_change)
            .boolean(false);
    }
private:
    User& user_;
};

// [int32 club level][int32 security level][bool ambassador]. Club level 2 while the user is in Habbo Club, else 0, as Arcturus.
class UserPermissionsComposer : public Composer {
public:
    explicit UserPermissionsComposer(const User& usr, int64_t now_s = core::now_us() / core::US_PER_S)
        : Composer(packets::out::USER_PERMISSIONS),
          club_level_(usr.inventory.club.active(now_s) ? 2 : 0),
          level_(usr.rank->level),
          ambassador_(usr.rank->ambassador == Access::Yes) {}

protected:
    void body(Writer& w) const override { w.i32(club_level_).i32(level_).boolean(ambassador_); }

private:
    int32_t club_level_;
    int32_t level_;
    bool ambassador_;
};

class AvailabilityStatusMessageComposer : public Composer {
public:
    AvailabilityStatusMessageComposer() : Composer(packets::out::AVAILABILITY_STATUS_MESSAGE) {}
    AvailabilityStatusMessageComposer(bool is_open, bool is_shutting_down, bool is_authentic_habbo)
        : Composer(packets::out::AVAILABILITY_STATUS_MESSAGE),
          is_open_(is_open),
          is_shutting_down_(is_shutting_down),
          is_authentic_habbo_(is_authentic_habbo) {}
protected:
    void body(Writer& w) const override { w.boolean(is_open_).boolean(is_shutting_down_).boolean(is_authentic_habbo_); }
private:
    bool is_open_ = true;
    bool is_shutting_down_ = false;
    bool is_authentic_habbo_ = true;
};

class PingComposer : public Composer {
public:
    PingComposer() : Composer(packets::out::PING) {}
};

// The rest of the login, in the order Arcturus sends it. Values Arcturus reads from its config or database are noted.

class EnableNotificationsComposer : public Composer {
public:
    explicit EnableNotificationsComposer(bool enabled = true) : Composer(packets::out::ENABLE_NOTIFICATIONS), enabled_(enabled) {}

protected:
    void body(Writer& w) const override { w.boolean(enabled_); }  // bubblealerts.enabled

private:
    bool enabled_;
};

class UserAchievementScoreComposer : public Composer {
public:
    explicit UserAchievementScoreComposer(const User& usr) : Composer(packets::out::USER_ACHIEVEMENT_SCORE), user_(usr) {}

protected:
    void body(Writer& w) const override { w.i32(user_.achievement_score); }

private:
    const User& user_;
};

// Arcturus always sends true. Nitro does not handle it.
class IsFirstLoginOfDayComposer : public Composer {
public:
    explicit IsFirstLoginOfDayComposer(bool first = true) : Composer(packets::out::IS_FIRST_LOGIN_OF_DAY), first_(first) {}

protected:
    void body(Writer& w) const override { w.boolean(first_); }

private:
    bool first_;
};

// [str box colour][str key colour]: no mystery box.
class MysteryBoxKeysComposer : public Composer {
public:
    MysteryBoxKeysComposer() : Composer(packets::out::MYSTERY_BOX_KEYS) {}

protected:
    void body(Writer& w) const override { w.str("").str(""); }
};

// Arcturus's fixed values. Nitro reads the first four: seconds left, furni limit, maximum furni limit, seconds left with grace.
class BuildersClubExpiredComposer : public Composer {
public:
    BuildersClubExpiredComposer() : Composer(packets::out::BUILDERS_CLUB_EXPIRED) {}

protected:
    void body(Writer& w) const override {
        constexpr int32_t forever = std::numeric_limits<int32_t>::max();
        w.i32(forever).i32(0).i32(100).i32(forever).i32(0);
    }
};

// [int32 n] per category [str name][int32 m] per topic [str name][int32 id][str action]
class CfhTopicsComposer : public Composer {
public:
    CfhTopicsComposer() : Composer(packets::out::CFH_TOPICS) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(std::size(cfh::CATEGORIES)));
        for (const cfh::Category& c : cfh::CATEGORIES) {
            w.str(c.name).i32(int32_t(c.topics.size()));
            for (const cfh::Topic& t : c.topics) w.str(t.name).i32(t.id).str(cfh::action_name(t.action));
        }
    }
};

// [int32 limit][int32 n][int32 room id]*n
class FavoriteRoomsCountComposer : public Composer {
public:
    explicit FavoriteRoomsCountComposer(const User& usr) : Composer(packets::out::FAVORITE_ROOMS_COUNT), user_(usr) {}

protected:
    void body(Writer& w) const override {
        w.i32(core::MAX_FAVORITE_ROOMS).i32(int32_t(user_.favorite_rooms.size()));
        for (int32_t id : user_.favorite_rooms) w.i32(id);
    }

private:
    const User& user_;
};

// Per game [int32 id][str name][str background colour][str text colour][str asset url][str support url]. Arcturus writes a
// third game, slotcar, after a count of 2, so clients never read it; it is left out here. The asset urls are Arcturus's
// images.gamecenter.* defaults.
class GameCenterGameListComposer : public Composer {
public:
    GameCenterGameListComposer() : Composer(packets::out::GAME_CENTER_GAME_LIST) {}

protected:
    void body(Writer& w) const override {
        w.i32(2);
        w.i32(0).str("snowwar").str("93d4f3").str("").str("c_images/gamecenter_snowwar/").str("");
        w.i32(3).str("basejump").str("68bbd2").str("").str("c_images/gamecenter_basejump/").str("");
    }
};

// [int32 game id][int32 free games left][int32 games played]
class GameCenterAccountInfoComposer : public Composer {
public:
    GameCenterAccountInfoComposer(int32_t game_id, int32_t games_left)
        : Composer(packets::out::GAME_CENTER_ACCOUNT_INFO), game_id_(game_id), games_left_(games_left) {}

protected:
    void body(Writer& w) const override { w.i32(game_id_).i32(games_left_).i32(1); }

private:
    int32_t game_id_;
    int32_t games_left_;
};

// Habbo Club status, worked out from the user's club history as Arcturus does. The values are fixed when it is constructed.
// Arcturus sends VIP set to everyone. Send it with send_user_club (hotel/users/club.hpp), which also records when it was sent.
class UserClubComposer : public Composer {
public:
    static constexpr int32_t RESPONSE_NORMAL = 0;
    static constexpr int32_t RESPONSE_LOGIN = 1;

    UserClubComposer(const User& usr, int32_t response_type, int64_t now_s)
        : Composer(packets::out::USER_CLUB), response_type_(response_type) {
        const inventory::ClubPeriod* p = usr.inventory.club.current(now_s);
        const int64_t remaining = p ? p->remaining_s(now_s) : 0;
        days_ = int32_t(remaining / 86400);
        minutes_ = int32_t((remaining + 59) / 60);  // rounded up
        if (days_ < 1 && minutes_ > 0) days_ = 1;
        past_s_ = usr.inventory.club.past_s(now_s);
        minutes_since_modified_ = int32_t(std::max<int64_t>(now_s - usr.club_message_last_modified_s, 0) / 60);
    }

protected:
    void body(Writer& w) const override {
        w.str("habbo_club");
        w.i32(days_).i32(0).i32(0).i32(response_type_);  // days to period end, member periods, periods subscribed ahead, response type
        w.boolean(past_s_ > 0).boolean(true);            // has ever been member, is VIP
        w.i32(0).i32(int32_t(past_s_ / 86400));          // past club days, past VIP days
        w.i32(minutes_).i32(minutes_since_modified_);    // minutes until expiration, minutes since last modified
    }

private:
    int32_t response_type_;
    int32_t days_ = 0;
    int32_t minutes_ = 0;
    int64_t past_s_ = 0;
    int32_t minutes_since_modified_ = 0;
};

// Achievement levels for the badge inventory: [int32 n] per achievement [str name][int32 m] per level [int32 level][int32 progress].
// From Redis: see hotel/users/achievements.hpp.
class InventoryAchievementsComposer : public Composer {
public:
    explicit InventoryAchievementsComposer(std::span<const Achievement> achievements)
        : Composer(packets::out::INVENTORY_ACHIEVEMENTS), achievements_(achievements) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(achievements_.size()));
        for (const Achievement& a : achievements_) {
            w.str(badge_name(a.name)).i32(for_each_level(a.levels, [](const AchievementLevel&) {}));
            for_each_level(a.levels, [&w](const AchievementLevel& l) { w.i32(l.level).i32(l.progress); });
        }
    }

private:
    std::span<const Achievement> achievements_;
};

// The achievements window: every achievement with the user's progress in it, as Arcturus's AchievementListComposer. Per achievement
// [int32 id][int32 level][str badge][int32 progress at the start of the level][int32 progress needed][int32 reward amount]
// [int32 reward type][int32 progress][bool final level reached][str category][str sub-category, unused][int32 level count]
// [int32 display method], then [str default category], empty. "level" is the one being worked on: the next, or the last once all
// are done. From Redis: see hotel/users/achievements.hpp.
class AchievementListComposer : public Composer {
public:
    AchievementListComposer(const User& usr, std::span<const Achievement> achievements)
        : Composer(packets::out::ACHIEVEMENT_LIST), user_(usr), achievements_(achievements) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(achievements_.size()));
        for (const Achievement& a : achievements_) {
            const int32_t progress = user_.achievement_progress(a.id);
            const AchievementState s = achievement_state(a, progress);
            const int32_t level = s.next ? s.next->level : s.current ? s.current->level : 0;
            std::string badge = "ACH_";
            badge.append(a.name).append(std::to_string(level));
            w.i32(a.id).i32(level).str(badge);
            w.i32(s.current ? s.current->progress : 0).i32(s.next ? s.next->progress : -1);
            w.i32(s.next ? s.next->reward_amount : -1).i32(s.next ? s.next->reward_type : -1);
            w.i32(std::max<int32_t>(progress, 0)).boolean(s.achieved);
            w.str(a.category).str("").i32(s.level_count).i32(s.achieved ? 1 : 0);
        }
        w.str("");
    }

private:
    const User& user_;
    std::span<const Achievement> achievements_;
};

// One achievement after the user's progress in it changed, as Arcturus's AchievementProgressComposer: AchievementList's fields for
// it, except that past the last level there is no next level, and that missing values are 0 rather than -1.
class AchievementProgressComposer : public Composer {
public:
    AchievementProgressComposer(const User& usr, const Achievement& a) : Composer(packets::out::ACHIEVEMENT_PROGRESS), user_(usr), a_(a) {}

protected:
    void body(Writer& w) const override {
        const int32_t progress = user_.achievement_progress(a_.id);
        AchievementState s = achievement_state(a_, progress);
        const bool at_last = s.current && s.current->level == s.level_count;  // Arcturus compares the level with the level count
        if (at_last) s.next.reset();
        const int32_t target = at_last ? s.current->level : s.next ? s.next->level : 1;
        std::string badge = "ACH_";
        badge.append(a_.name).append(std::to_string(target));
        w.i32(a_.id).i32(target).str(badge);
        w.i32(s.current ? s.current->progress : 0).i32(s.next ? s.next->progress : 0);
        w.i32(s.next ? s.next->reward_amount : 0).i32(s.next ? s.next->reward_type : 0);
        w.i32(std::max<int32_t>(progress, 0)).boolean(s.achieved);
        w.str(a_.category).str("").i32(s.level_count).i32(0);
    }

private:
    const User& user_;
    const Achievement& a_;
};

// A level reached, for the client's notification, as Arcturus's AchievementUnlockedComposer sends it: [int32 achievement id]
// [int32 level][int32 144][str badge][int32 reward amount][int32 reward type][int32 0][int32 10][int32 21][str previous level's badge]
// [str category, upper case][bool true]. Nitro reads it as type, level, badge id, badge, points, reward points, reward type, bonus
// points, achievement id, removed badge, category, show dialog: Arcturus's fixed numbers land in its badge id, bonus and id fields.
class AchievementUnlockedComposer : public Composer {
public:
    AchievementUnlockedComposer(const Achievement& a, const AchievementLevel& level)
        : Composer(packets::out::ACHIEVEMENT_UNLOCKED), a_(a), level_(level) {}

protected:
    void body(Writer& w) const override {
        std::string badge = "ACH_";
        badge.append(a_.name);
        std::string previous = level_.level > 1 ? badge + std::to_string(level_.level - 1) : "";
        badge += std::to_string(level_.level);
        std::string category(a_.category);
        for (char& ch : category) ch = char(std::toupper(uint8_t(ch)));  // Arcturus sends the enum's name
        w.i32(a_.id).i32(level_.level).i32(144).str(badge);
        w.i32(level_.reward_amount).i32(level_.reward_type).i32(0).i32(10).i32(21);
        w.str(previous).str(category).boolean(true);
    }

private:
    const Achievement& a_;
    AchievementLevel level_;
};

// [int32 badge id][str badge code]: a badge the user did not have.
class AddUserBadgeComposer : public Composer {
public:
    explicit AddUserBadgeComposer(const inventory::Badge& b) : Composer(packets::out::ADD_USER_BADGE), id_(b.id), code_(b.code) {}

protected:
    void body(Writer& w) const override { w.i32(id_).str(code_); }

private:
    int32_t id_;
    std::string code_;
};

// Items to mark as new in the inventory: [int32 1][int32 category][int32 1][int32 id], for one item.
class AddHabboItemComposer : public Composer {
public:
    static constexpr int32_t CATEGORY_BADGE = 4;

    AddHabboItemComposer(int32_t category, int32_t id) : Composer(packets::out::ADD_HABBO_ITEM), category_(category), id_(id) {}

protected:
    void body(Writer& w) const override { w.i32(1).i32(category_).i32(1).i32(id_); }

private:
    int32_t category_;
    int32_t id_;
};

// [int32 balance][int32 amount added][int32 currency type]: activity points given.
class UserPointsComposer : public Composer {
public:
    UserPointsComposer(int32_t balance, int32_t added, int32_t type)
        : Composer(packets::out::USER_POINTS), balance_(balance), added_(added), type_(type) {}

protected:
    void body(Writer& w) const override { w.i32(balance_).i32(added_).i32(type_); }

private:
    int32_t balance_, added_, type_;
};

// The navigator's saved searches. [int32 n] per search [int32 id][str code][str filter][str localization], localization empty.
class NavigatorSavedSearchesComposer : public Composer {
public:
    explicit NavigatorSavedSearchesComposer(std::span<const SavedSearch> searches)
        : Composer(packets::out::NAVIGATOR_SAVED_SEARCHES), searches_(searches) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(searches_.size()));
        for (const SavedSearch& s : searches_) w.i32(s.id).str(s.code).str(s.filter).str("");
    }

private:
    std::span<const SavedSearch> searches_;
};

class UserCreditsComposer : public Composer {
public:
    UserCreditsComposer(User& usr) : Composer(packets::out::USER_CREDITS), credits_(usr.credits) {}
    UserCreditsComposer(int32_t credits) : Composer(packets::out::USER_CREDITS), credits_(credits) {}
protected:
    void body(Writer& w) const override { w.str(std::to_string(credits_) + ".0"); }
private:
    int32_t credits_;
};

class UserCurrencyComposer : public Composer {
public:
    UserCurrencyComposer(User& usr) : Composer(packets::out::USER_CURRENCY), user_(usr) {}
protected:
    void body(Writer& w) const override {
        w.i32(std::size(hotel::DEFAULT_CURRENCIES));
        for (int32_t type : hotel::DEFAULT_CURRENCIES) {
            w.i32(type).i32(user_.currency(type));
        }
    }
private:
    User& user_;
};

class EffectsListAddComposer : public Composer {
public:
    EffectsListAddComposer(int32_t effect_id, int32_t duration)
        : Composer(packets::out::EFFECTS_LIST_ADD), effect_id_(effect_id), duration_(duration) {}
protected:
    void body(Writer& w) const override {
        w.i32(effect_id_).i32(0).i32(duration_ > 0 ? duration_ : std::numeric_limits<int32_t>::max()).boolean(duration_ <= 0);
    }
private:
    int32_t effect_id_ = 0;
    int32_t duration_ = 86400;
};

// The answer to RequestInitFriends, before the Friends pages: the friend limits, and the categories (none: Arcturus never creates
// any). acc_infinite_friends lifts the limits.
class MessengerInitComposer : public Composer {
public:
    explicit MessengerInitComposer(const User& usr) : Composer(packets::out::MESSENGER_INIT), infinite_(allowed(usr.rank->infinite_friends, false)) {}
protected:
    void body(Writer& w) const override {
        constexpr int32_t INFINITE = std::numeric_limits<int32_t>::max();
        w.i32(infinite_ ? INFINITE : MAXIMUM_FRIENDS).i32(1337).i32(infinite_ ? INFINITE : MAXIMUM_FRIENDS_HC).i32(0);
    }
private:
    bool infinite_;
};

namespace detail {
// One friend, as Friends and UpdateFriend write them (Arcturus's MessengerBuddy.serialize). relation is the one the receiver picked.
inline void write_friend(Writer& w, const User& u, Relation relation, bool with_look) {
    w.i32(u.id).str(u.username()).i32(u.gender() == "M" ? 0 : 1).boolean(u.online()).boolean(u.in_room());
    w.str(with_look ? std::string_view{u.look()} : "").i32(0).str(u.motto());  // category: none, Arcturus never creates any
    w.str("").str("");  // last seen, real name
    w.boolean(false).boolean(false).boolean(false);  // offline messaging, and two unknowns
    w.i16(int16_t(relation));
}
}  // namespace detail

// One page of a user's friends, read from the graph while it is written. A friend's look is only sent while they are online.
class FriendsComposer : public Composer {
public:
    FriendsComposer(const FriendGraph& graph, const User& usr, int32_t total_pages, int32_t page)
        : Composer(packets::out::FRIENDS), graph_(graph), user_id_(usr.id), total_pages_(total_pages), page_(page) {}
protected:
    void body(Writer& w) const override {
        auto friends = graph_.friends_of(user_id_) | std::views::drop(size_t(page_) * FRIENDS_PER_PAGE) |
                       std::views::take(FRIENDS_PER_PAGE);
        w.i32(total_pages_).i32(page_).i32(int32_t(std::ranges::distance(friends)));
        for (const FriendRef f : friends) detail::write_friend(w, f.user(), f.relation(), f.user().online());
    }
private:
    const FriendGraph& graph_;
    int32_t user_id_;
    int32_t total_pages_;
    int32_t page_;
};

// The answer to GetFriendRequests: the requests the user got, oldest first, as each sender's id, name and look (Arcturus's
// LoadFriendRequestsComposer). Nitro takes the id as both the request's and the sender's.
class LoadFriendRequestsComposer : public Composer {
public:
    LoadFriendRequestsComposer(const FriendGraph& graph, const User& usr)
        : Composer(packets::out::LOAD_FRIEND_REQUESTS), graph_(graph), user_id_(usr.id) {}
protected:
    void body(Writer& w) const override {
        auto senders = graph_.requests_to(user_id_);  // not const: a filter_view can only be iterated when mutable
        const auto count = int32_t(std::ranges::distance(senders));
        w.i32(count).i32(count);  // the total, then the number in this packet: always all of them
        for (const int32_t id : senders) {
            const User& u = *graph_.users().find_by_id(id);  // senders are users: remove_user drops their requests
            w.i32(id).str(u.username()).str(u.look());
        }
    }
private:
    const FriendGraph& graph_;
    int32_t user_id_;
};

// A change to one friend in the receiver's list: added, updated, or removed (then only the id is sent), as Arcturus's
// UpdateFriendComposer. No categories.
class UpdateFriendComposer : public Composer {
public:
    enum class Action : int32_t { Removed = -1, Updated = 0, Added = 1 };
    // relation: the one the receiver picked for the friend.
    UpdateFriendComposer(const User& friend_user, Relation relation, Action action)
        : Composer(packets::out::UPDATE_FRIEND), friend_(friend_user), relation_(relation), action_(action) {}
protected:
    void body(Writer& w) const override {
        w.i32(0).i32(1).i32(int32_t(action_));  // categories, updates, and this one's action
        if (action_ == Action::Removed)
            w.i32(friend_.id);
        else
            detail::write_friend(w, friend_, relation_, true);
    }
private:
    const User& friend_;
    Relation relation_;
    Action action_;
};

// Friends removed from the receiver's list: UpdateFriend with only removals (Arcturus's RemoveFriendComposer).
class RemoveFriendsComposer : public Composer {
public:
    explicit RemoveFriendsComposer(std::span<const int32_t> ids) : Composer(packets::out::UPDATE_FRIEND), ids_(ids) {}
protected:
    void body(Writer& w) const override {
        w.i32(0).i32(int32_t(ids_.size()));  // no categories, then one removal per id
        for (const int32_t id : ids_) w.i32(int32_t(UpdateFriendComposer::Action::Removed)).i32(id);
    }
private:
    std::span<const int32_t> ids_;
};

// A friend request has arrived, from this user (Arcturus's FriendRequestComposer).
class NewFriendRequestComposer : public Composer {
public:
    explicit NewFriendRequestComposer(const User& from) : Composer(packets::out::NEW_FRIEND_REQUEST), from_(from) {}
protected:
    void body(Writer& w) const override { w.i32(from_.id).str(from_.username()).str(from_.look()); }
private:
    const User& from_;
};

// The answer to SearchUser: the matching friends, then the other matching users (Arcturus's UserSearchResultComposer, with its
// gender always 1 and its empty last-online and real-name fields). An other's look is only sent while they are online.
class UserSearchResultComposer : public Composer {
public:
    UserSearchResultComposer(std::span<const User* const> friends, std::span<const User* const> others)
        : Composer(packets::out::USER_SEARCH_RESULT), friends_(friends), others_(others) {}
protected:
    void body(Writer& w) const override {
        for (const bool are_friends : {true, false}) {
            const auto users = are_friends ? friends_ : others_;
            w.i32(int32_t(users.size()));
            for (const User* u : users) {
                w.i32(u->id).str(u->username()).str(u->motto()).boolean(false).boolean(false).str("").i32(1);
                w.str(are_friends || u->online() ? std::string_view{u->look()} : "").str("");
            }
        }
    }
private:
    std::span<const User* const> friends_;
    std::span<const User* const> others_;
};

// A private message from a friend (Arcturus's FriendChatMessageComposer), delivered at once: 0 seconds since it was sent.
class FriendChatMessageComposer : public Composer {
public:
    FriendChatMessageComposer(int32_t from_id, std::string_view message)
        : Composer(packets::out::FRIEND_CHAT_MESSAGE), from_id_(from_id), message_(message) {}
protected:
    void body(Writer& w) const override { w.i32(from_id_).str(message_).i32(0); }
private:
    int32_t from_id_;
    std::string_view message_;
};

// Why a friend request could not be made or accepted (Arcturus's FriendRequestErrorComposer).
class FriendRequestErrorComposer : public Composer {
public:
    enum class Error : int32_t { OwnListFull = 1, TargetListFull = 2, TargetNotAccepting = 3, TargetNotFound = 4 };
    explicit FriendRequestErrorComposer(Error e) : Composer(packets::out::FRIEND_REQUEST_ERROR), error_(e) {}
protected:
    void body(Writer& w) const override { w.i32(0).i32(int32_t(error_)); }  // the client message id, unused, then the error
private:
    Error error_;
};

// The navigator's views (Arcturus's NewNavigatorMetaDataComposer), each with no saved searches of its own.
class NewNavigatorMetaDataComposer : public Composer {
public:
    explicit NewNavigatorMetaDataComposer() : Composer(packets::out::NEW_NAVIGATOR_META_DATA) {}
protected:
    void body(Writer& w) const override {
        w.i32(4).str("official_view").i32(0).str("hotel_view").i32(0).str("roomads_view").i32(0).str("myworld_view").i32(0);
    }
};

// Where the navigator window goes (Arcturus's NewNavigatorSettingsComposer).
class NewNavigatorSettingsComposer : public Composer {
public:
    explicit NewNavigatorSettingsComposer(const NavigatorWindow& window)
        : Composer(packets::out::NEW_NAVIGATOR_SETTINGS), window_(window) {}
protected:
    void body(Writer& w) const override {
        w.i32(window_.x).i32(window_.y).i32(window_.width).i32(window_.height).boolean(window_.open_searches).i32(0);
    }
private:
    const NavigatorWindow& window_;
};

// Rooms lifted to the top of the navigator: none (Arcturus's NewNavigatorLiftedRoomsComposer).
class NewNavigatorLiftedRoomsComposer : public Composer {
public:
    NewNavigatorLiftedRoomsComposer() : Composer(packets::out::NEW_NAVIGATOR_LIFTED_ROOMS) {}
protected:
    void body(Writer& w) const override { w.i32(0); }
};

// The result lists shown collapsed: Arcturus's fixed list.
class NewNavigatorCollapsedCategoriesComposer : public Composer {
public:
    NewNavigatorCollapsedCategoriesComposer() : Composer(packets::out::NEW_NAVIGATOR_COLLAPSED_CATEGORIES) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(std::size(COLLAPSED_CATEGORIES)));
        for (const std::string_view code : COLLAPSED_CATEGORIES) w.str(code);
    }
};

// The room event categories (Arcturus's NewNavigatorEventCategoriesComposer).
class NewNavigatorEventCategoriesComposer : public Composer {
public:
    NewNavigatorEventCategoriesComposer() : Composer(packets::out::NEW_NAVIGATOR_EVENT_CATEGORIES) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(std::size(EVENT_CATEGORIES)));
        for (const EventCategory& e : EVENT_CATEGORIES) w.i32(e.id).str(e.caption).boolean(e.visible);
    }
};

// The room categories a user may pick (Arcturus's RoomCategoriesComposer): a caption that is a text key ("${...}") goes only as the
// category's key, any other also as its global key.
class RoomCategoriesComposer : public Composer {
public:
    explicit RoomCategoriesComposer(std::span<const RoomCategory> categories)
        : Composer(packets::out::ROOM_CATEGORIES), categories_(categories) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(categories_.size()));
        for (const RoomCategory& c : categories_) {
            w.i32(c.id).str(c.caption).boolean(true).boolean(false).str(c.caption);  // visible, not automatic
            w.str(c.caption.starts_with("${") ? std::string_view{} : c.caption).boolean(false);  // global key, not staff only
        }
    }
private:
    std::span<const RoomCategory> categories_;
};

// Whether the user may create another room, and how many they may have (Arcturus's CanCreateRoomComposer).
class CanCreateRoomComposer : public Composer {
public:
    CanCreateRoomComposer(int32_t count, int32_t max) : Composer(packets::out::CAN_CREATE_ROOM), count_(count), max_(max) {}
protected:
    void body(Writer& w) const override { w.i32(count_ >= max_ ? 1 : 0).i32(max_); }
private:
    int32_t count_;
    int32_t max_;
};

// The room just created (Arcturus's RoomCreatedComposer).
class RoomCreatedComposer : public Composer {
public:
    explicit RoomCreatedComposer(const Room& room) : Composer(packets::out::ROOM_CREATED), room_(room) {}
protected:
    void body(Writer& w) const override { w.i32(room_.id).str(room_.name); }
private:
    const Room& room_;
};

namespace detail {
// One room as the navigator lists it (Arcturus's Room.serialize). No room here is public, in a group or promoted, so the flags are
// always 8 (a guest room) and nothing follows them.
inline void write_room(Writer& w, const Room& r) {
    const User* owner = g_users.find_by_id(r.owner_id);
    w.i32(r.id).str(r.name).i32(r.owner_id).str(owner ? std::string_view{owner->username()} : "");
    w.i32(int32_t(r.state)).i32(r.user_count()).i32(r.users_max).str(r.description);
    w.i32(0).i32(r.score).i32(0).i32(r.category);
    w.i32(int32_t(r.tags.size()));
    for (const std::string& t : r.tags) w.str(t);
    w.i32(8);
}
}  // namespace detail

// The answer to a navigator search (Arcturus's NewNavigatorSearchResultsComposer).
class NewNavigatorSearchResultsComposer : public Composer {
public:
    NewNavigatorSearchResultsComposer(std::string_view view, std::string_view query, std::span<const NavigatorResultList> lists)
        : Composer(packets::out::NEW_NAVIGATOR_SEARCH_RESULTS), view_(view), query_(query), lists_(lists) {}
protected:
    void body(Writer& w) const override {
        w.str(view_).str(query_).i32(int32_t(lists_.size()));
        for (const NavigatorResultList& l : lists_) {
            w.str(l.code).str(l.query).i32(int32_t(l.action)).boolean(l.collapsed).i32(l.thumbnails ? 1 : 0);
            w.i32(int32_t(l.rooms.size()));
            for (const Room* r : l.rooms) detail::write_room(w, *r);
        }
    }
private:
    std::string_view view_;
    std::string_view query_;
    std::span<const NavigatorResultList> lists_;
};

}  // namespace hotel
