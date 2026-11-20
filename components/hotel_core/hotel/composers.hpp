// Outgoing packets. Each one is a Composer subclass that writes its fields in body().
#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>
#include <string>

#include "core/clock.hpp"
#include "core/config.hpp"
#include "hotel/achievements.hpp"
#include "hotel/cfh.hpp"
#include "hotel/codec.hpp"
#include "hotel/navigator.hpp"
#include "hotel/packets.hpp"
#include "hotel/inventory/effects.hpp"
#include "hotel/users.hpp"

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
        if (effects_.empty())
        {
            w.i32(0);
            return;
        }
        w.i32(effects_.size());
        for (const inventory::UserEffect& eff : effects_) {
            w.i32(eff.effect).i32(0).i32(eff.duration > 0 ? eff.duration : std::numeric_limits<int32_t>::max()).i32(eff.duration > 0 ? (eff.total - (eff.enabled ? 1 : 0)) : 0);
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
    NewUserIdentityComposer()
        : Composer(packets::out::NEW_USER_IDENTITY){}
protected:
    void body(Writer& w) const override {
        w.i32(1);
    }
};

class UserDataComposer : public Composer {
public:
    UserDataComposer(User& usr)
        : Composer(packets::out::USER_DATA), user_(usr) {}
protected:
    void body(Writer& w) const override {
        w.i32(user_.id).str(user_.username).str(user_.look).str(user_.gender).str(user_.motto).str(user_.username).boolean(false).i32(user_.respect_points_received).i32(user_.respect_points_to_give).i32(user_.pet_respect_points_to_give).boolean(false).str("01-01-1970 00:00:00").boolean(user_.allow_name_change).boolean(false);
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
    AvailabilityStatusMessageComposer()
        : Composer(packets::out::AVAILABILITY_STATUS_MESSAGE) {}
    AvailabilityStatusMessageComposer(bool is_open, bool is_shutting_down, bool is_authentic_habbo)
        : Composer(packets::out::AVAILABILITY_STATUS_MESSAGE), is_open_(is_open), is_shutting_down_(is_shutting_down), is_authentic_habbo_(is_authentic_habbo) {}
protected:
    void body(Writer& w) const override {
        w.boolean(is_open_).boolean(is_shutting_down_).boolean(is_authentic_habbo_);
    }
private:
    bool is_open_ = true;
    bool is_shutting_down_ = false;
    bool is_authentic_habbo_ = true;
};

class PingComposer : public Composer {
public:
    PingComposer()
        : Composer(packets::out::PING) {}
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
// Arcturus sends VIP set to everyone. Send it with send_user_club (hotel/club.hpp), which also records when it was sent.
class UserClubComposer : public Composer {
public:
    static constexpr int32_t RESPONSE_NORMAL = 0;
    static constexpr int32_t RESPONSE_LOGIN = 1;

    UserClubComposer(const User& usr, int32_t response_type, int64_t now_s) : Composer(packets::out::USER_CLUB), response_type_(response_type) {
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
        w.boolean(past_s_ > 0).boolean(true);             // has ever been member, is VIP
        w.i32(0).i32(int32_t(past_s_ / 86400));           // past club days, past VIP days
        w.i32(minutes_).i32(minutes_since_modified_);     // minutes until expiration, minutes since last modified
    }

private:
    int32_t response_type_;
    int32_t days_ = 0;
    int32_t minutes_ = 0;
    int64_t past_s_ = 0;
    int32_t minutes_since_modified_ = 0;
};

// Achievement levels for the badge inventory: [int32 n] per achievement [str name][int32 m] per level [int32 level][int32 progress].
// From Redis: see hotel/achievements.hpp.
class InventoryAchievementsComposer : public Composer {
public:
    explicit InventoryAchievementsComposer(std::span<const AchievementLevels> achievements)
        : Composer(packets::out::INVENTORY_ACHIEVEMENTS), achievements_(achievements) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(achievements_.size()));
        for (const AchievementLevels& a : achievements_) {
            w.str(badge_name(a.name)).i32(for_each_level(a.levels, [](int32_t, int32_t) {}));
            for_each_level(a.levels, [&w](int32_t level, int32_t progress) { w.i32(level).i32(progress); });
        }
    }

private:
    std::span<const AchievementLevels> achievements_;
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

class EffectsListAddComposer : public Composer {
public:
    EffectsListAddComposer(int32_t effect_id, int32_t duration)
        : Composer(packets::out::EFFECTS_LIST_ADD), effect_id_(effect_id), duration_(duration) {}
protected:
    void body(Writer& w) const override {
        w.i32(effect_id_).i32(0).i32(duration_ > 0 ? duration_ : std::numeric_limits<int>::max()).boolean(duration_ <= 0);
    }
private:
    int32_t effect_id_ = 0;
    int32_t duration_ = 86400;
};

}  // namespace hotel
