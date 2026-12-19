// Outgoing packets about the user: login, their data and rank, club, achievements, currencies, and the login-time extras.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include <string_view>

#include "core/clock.hpp"
#include "hotel/inventory/club.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/cfh.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

// Empty in Nitro v1. WIN63's AuthenticationOK: [int32 account][int32 n][int16 suggested login action]*[int32 identity], the user's
// id as both, as turbo-cloud sends it, and no login actions (the hotel has no new user flow to suggest).
class SecureLoginOKComposer : public Composer {
public:
    explicit SecureLoginOKComposer(int32_t user_id) : Composer(packets::out::SECURE_LOGIN_OK), user_id_(user_id) {}
protected:
    void body(Writer& w) const override {
        if (w.revision() == Revision::Win63) w.i32(user_id_).i32(0).i32(user_id_);
    }
private:
    int32_t user_id_;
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
            .i32(user_.respect_points_received())
            .i32(user_.respect_points_to_give())
            .i32(user_.pet_respect_points_to_give())
            .boolean(false)
            .str("01-01-1970 00:00:00")
            .boolean(user_.allow_name_change())
            .boolean(false);
        // WIN63's UserObject goes on: trade locked, name colour (none), respect replenishes left (the hotel has none to give) and
        // the respect a day.
        if (w.revision() == Revision::Win63) w.boolean(false).str("").i32(0).i32(int32_t(User::DAILY_RESPECT));
    }
private:
    User& user_;
};

// [int32 n] per perk [str code][str requirement][bool allowed]: Arcturus's list as it is, CALL_ON_HELPERS twice included. TRADE is the
// user's can_trade (the hotel's trading does not need the perk).
class UserPerksComposer : public Composer {
public:
    explicit UserPerksComposer(const User& usr) : Composer(packets::out::USER_PERKS), user_(usr) {}

protected:
    void body(Writer& w) const override {
        const Rank& r = user_.rank();
        auto has = [](Access a) { return allowed(a, false); };
        const struct {
            const char* code;
            const char* requirement;
            bool allowed;
        } perks[] = {
            {"USE_GUIDE_TOOL", "requirement.unfulfilled.helper_level_4", has(r.helper_use_guide_tool)},
            {"GIVE_GUIDE_TOURS", "", has(r.helper_give_guide_tours)},
            {"JUDGE_CHAT_REVIEWS", "requirement.unfulfilled.helper_level_6", has(r.helper_judge_chat_reviews)},
            {"VOTE_IN_COMPETITIONS", "requirement.unfulfilled.helper_level_2", true},
            {"CALL_ON_HELPERS", "", true},
            {"CITIZEN", "", true},
            {"TRADE", "requirement.unfulfilled.no_trade_lock", user_.can_trade},
            {"HEIGHTMAP_EDITOR_BETA", "requirement.unfulfilled.feature_disabled", has(r.floorplan_editor)},
            {"BUILDER_AT_WORK", "", true},
            {"CALL_ON_HELPERS", "", true},
            {"CAMERA", "", has(r.camera)},
            {"NAVIGATOR_PHASE_TWO_2014", "", true},
            {"MOUSE_ZOOM", "", true},
            {"NAVIGATOR_ROOM_THUMBNAIL_CAMERA", "", true},
            {"HABBO_CLUB_OFFER_BETA", "", true},
        };
        w.i32(int32_t(std::size(perks)));
        for (const auto& p : perks) w.str(p.code).str(p.requirement).boolean(p.allowed);
    }

private:
    const User& user_;
};

// [int32 result][str name][int32 count][str suggestion]...: whether the user may change their name to name.
class NameCheckResultComposer : public Composer {
public:
    enum Result : int32_t { AVAILABLE = 0, TOO_SHORT = 2, TOO_LONG = 3, NOT_VALID = 4, TAKEN = 5 };
    NameCheckResultComposer(Result result, std::string_view name, std::vector<std::string> suggestions = {})
        : Composer(packets::out::NAME_CHECK_RESULT), result_(result), name_(name), suggestions_(std::move(suggestions)) {}

protected:
    void body(Writer& w) const override {
        w.i32(result_).str(name_).i32(int32_t(suggestions_.size()));
        for (const std::string& s : suggestions_) w.str(s);
    }

private:
    Result result_;
    std::string_view name_;
    std::vector<std::string> suggestions_;
};

// [int32 0][str name][int32 0]: the user's name is name now.
class NameChangedComposer : public Composer {
public:
    explicit NameChangedComposer(std::string_view name) : Composer(packets::out::NAME_CHANGED), name_(name) {}

protected:
    void body(Writer& w) const override { w.i32(0).str(name_).i32(0); }

private:
    std::string_view name_;
};

// [int32 n][str message]*: Arcturus's MessagesForYouComposer, the client's "messages for you" (MOTD) window.
class MessagesForYouComposer : public Composer {
public:
    explicit MessagesForYouComposer(std::vector<std::string> messages)
        : Composer(packets::out::MESSAGES_FOR_YOU), messages_(std::move(messages)) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(messages_.size()));
        for (const std::string& m : messages_) w.str(m);
    }

private:
    std::vector<std::string> messages_;
};

// [str look][str gender]: Arcturus's UpdateUserLookComposer, the user's own new clothes.
class UpdateLookComposer : public Composer {
public:
    explicit UpdateLookComposer(const User& u) : Composer(packets::out::UPDATE_LOOK), user_(u) {}

protected:
    void body(Writer& w) const override { w.str(user_.look()).str(user_.gender()); }

private:
    const User& user_;
};

// [str message][str link]: Arcturus's StaffAlertWithLinkComposer (Nitro's ModeratorMessage): a staff alert, with a link or "".
class ModeratorMessageComposer : public Composer {
public:
    ModeratorMessageComposer(std::string message, std::string link)
        : Composer(packets::out::MODERATOR_MESSAGE), message_(std::move(message)), link_(std::move(link)) {}

protected:
    void body(Writer& w) const override { w.str(message_).str(link_); }

private:
    std::string message_, link_;
};

// [int32 code][str message]: IssueCloseNotification (Arcturus's ModToolIssueHandledComposer), a moderator's message or what became
// of one's call for help; and CallForHelpResult (ModToolReportReceivedAlertComposer).
class CodeMessageComposer : public Composer {
public:
    // IssueCloseNotification's codes.
    static constexpr int32_t HANDLED = 0, USELESS = 1, ABUSIVE = 2;
    static constexpr int32_t REPORT_RECEIVED = 0;  // CallForHelpResult's
    CodeMessageComposer(uint16_t header, int32_t code, std::string message) : Composer(header), code_(code), message_(std::move(message)) {}

protected:
    void body(Writer& w) const override { w.i32(code_).str(message_); }

private:
    int32_t code_;
    std::string message_;
};

// ConnectionError: [int32 message id][int32 code][str timestamp], an HTTP-like code (Arcturus's ConnectionErrorComposer(code)). What
// the forums answer a request they refuse (400 bad, 401 not a member, 403 not allowed, 404 no such thing, 500 not kept), and a
// YouTube TV one it cannot play (1000).
class ConnectionErrorComposer : public Composer {
public:
    explicit ConnectionErrorComposer(int32_t code) : Composer(packets::out::CONNECTION_ERROR), code_(code) {}

protected:
    void body(Writer& w) const override { w.i32(0).i32(code_).str(""); }

private:
    int32_t code_;
};

// A message box: Arcturus's habbo.alert.
class GenericAlertComposer : public Composer {
public:
    explicit GenericAlertComposer(std::string message) : Composer(packets::out::GENERIC_ALERT), message_(std::move(message)) {}

protected:
    void body(Writer& w) const override { w.str(message_); }

private:
    std::string message_;
};

// [int32 result][str username]: Arcturus's RoomUserIgnoredComposer. Nitro adds the user to its ignore list on IGNORED and takes
// them off on UNIGNORED. (Arcturus also sends 2, which Nitro takes for "ignored, the oldest dropped", for a muted user: not here.)
class IgnoreResultComposer : public Composer {
public:
    static constexpr int32_t IGNORED = 1, UNIGNORED = 3;
    IgnoreResultComposer(int32_t result, std::string_view username)
        : Composer(packets::out::IGNORE_RESULT), result_(result), username_(username) {}

protected:
    void body(Writer& w) const override { w.i32(result_).str(username_); }

private:
    int32_t result_;
    std::string_view username_;
};

// [int32 system volume][int32 furni volume][int32 trax volume][bool old chat][bool block room invites][bool block camera follow]
// [int32 ui flags][int32 chat colour]: the user's settings (User::ClientSettings).
class MeMenuSettingsComposer : public Composer {
public:
    explicit MeMenuSettingsComposer(const User& usr) : Composer(packets::out::ME_MENU_SETTINGS), s_(usr.settings) {}

protected:
    void body(Writer& w) const override {
        w.i32(s_.volume_system).i32(s_.volume_furni).i32(s_.volume_trax);
        w.boolean(s_.old_chat).boolean(s_.block_room_invites).boolean(s_.block_camera_follow).i32(s_.ui_flags).i32(s_.chat_color);
        // WIN63's AccountPreferences goes on with the wired editor's: no menu or inspect button, play test off, the variable syntax
        // mode turbo-cloud starts a user with (1), and wired whispers on. What comes after those the client reads only if sent.
        if (w.revision() == Revision::Win63) w.boolean(false).boolean(false).boolean(false).i32(1).boolean(false);
    }

private:
    const User::ClientSettings& s_;
};

// [int32 club level][int32 security level][bool ambassador]. Club level 2 while the user is in Habbo Club, else 0, as Arcturus.
class UserPermissionsComposer : public Composer {
public:
    explicit UserPermissionsComposer(const User& usr, int64_t now_s = core::now_us() / core::US_PER_S)
        : Composer(packets::out::USER_PERMISSIONS),
          club_level_(usr.inventory.club.active(now_s) ? 2 : 0),
          level_(usr.rank().level),
          ambassador_(usr.rank().ambassador == Access::Yes) {}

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
    void body(Writer& w) const override { w.i32(user_.achievement_score()); }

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

// [int32 seconds left][int32 furni limit][int32 maximum furni limit][int32 seconds left with grace], Arcturus's fixed values.
// Arcturus appends a fifth int (0) that Nitro never reads; it is left out here so the client reads the whole packet.
class BuildersClubExpiredComposer : public Composer {
public:
    BuildersClubExpiredComposer() : Composer(packets::out::BUILDERS_CLUB_EXPIRED) {}

protected:
    void body(Writer& w) const override {
        constexpr int32_t forever = std::numeric_limits<int32_t>::max();
        w.i32(forever).i32(0).i32(100).i32(forever);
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
    static constexpr int32_t RESPONSE_DISCOUNT_AVAILABLE = 3;
    // subscriptions.hc.discount.days_before_end (the discount is on): a normal or login UserClub says the discount is there
    // from this many days left.
    static constexpr int32_t DISCOUNT_DAYS_BEFORE_END = 7;

    UserClubComposer(const User& usr, int32_t response_type, int64_t now_s)
        : Composer(packets::out::USER_CLUB), response_type_(response_type) {
        const inventory::ClubPeriod* p = usr.inventory.club.current(now_s);
        const int64_t remaining = p ? p->remaining_s(now_s) : 0;
        days_ = int32_t(remaining / 86400);
        minutes_ = int32_t((remaining + 59) / 60);  // rounded up
        if (days_ < 1 && minutes_ > 0) days_ = 1;
        if (response_type_ <= RESPONSE_LOGIN && remaining > 0 && days_ <= DISCOUNT_DAYS_BEFORE_END)
            response_type_ = RESPONSE_DISCOUNT_AVAILABLE;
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

// One achievement in InventoryAchievements: [str name][int32 m] per level [int32 level][int32 progress].
inline void write_inventory_achievement(Writer& w, const Achievement& a) {
    w.str(badge_name(a.name)).i32(for_each_level(a.levels, [](const AchievementLevel&) {}));
    for_each_level(a.levels, [&w](const AchievementLevel& l) { w.i32(l.level).i32(l.progress); });
}

// Achievement levels for the badge inventory: [int32 n] then n of write_inventory_achievement. From Redis: see
// hotel/users/achievements.hpp.
class InventoryAchievementsComposer : public Composer {
public:
    explicit InventoryAchievementsComposer(std::span<const Achievement> achievements)
        : Composer(packets::out::INVENTORY_ACHIEVEMENTS), achievements_(achievements) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(achievements_.size()));
        for (const Achievement& a : achievements_) write_inventory_achievement(w, a);
    }

private:
    std::span<const Achievement> achievements_;
};

// WIN63's achievement data ends with the achievement's state, a short: enabled (Habbo's and turbo-cloud's 1), as every achievement the
// hotel lists is.
constexpr int16_t ACHIEVEMENT_ENABLED = 1;

// One achievement in AchievementList (below), with the user's progress in it.
inline void write_listed_achievement(Writer& w, const User& user, const Achievement& a) {
    const int32_t progress = user.achievement_progress(a.id);
    const AchievementState s = achievement_state(a, progress);
    const int32_t level = s.next ? s.next->level : s.current ? s.current->level : 0;
    std::string badge = "ACH_";
    badge.append(a.name).append(std::to_string(level));
    w.i32(a.id).i32(level).str(badge);
    w.i32(s.current ? s.current->progress : 0).i32(s.next ? s.next->progress : -1);
    w.i32(s.next ? s.next->reward_amount : -1).i32(s.next ? s.next->reward_type : -1);
    w.i32(std::max<int32_t>(progress, 0)).boolean(s.achieved);
    w.str(a.category).str("").i32(s.level_count).i32(s.achieved ? 1 : 0);
    if (w.revision() == Revision::Win63) w.i16(ACHIEVEMENT_ENABLED);
}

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
        for (const Achievement& a : achievements_) write_listed_achievement(w, user_, a);
        w.str("");
    }

private:
    const User& user_;
    std::span<const Achievement> achievements_;
};

// InventoryAchievements or AchievementList from entries written earlier (write_inventory_achievement, write_listed_achievement), in
// the revision it is composed in: [int32 count][entries], and AchievementList's empty default category after them. The lists are
// built this way a few achievements at a time (hotel/users/achievements.cpp), so all of them are never in memory at once.
class WrittenAchievementsComposer : public Composer {
public:
    // entries: their bytes in order, in as many pieces as they were written in.
    WrittenAchievementsComposer(uint16_t header, int32_t count, std::span<const std::vector<uint8_t>> entries)
        : Composer(header), header_(header), count_(count), entries_(entries) {}

protected:
    void body(Writer& w) const override {
        w.i32(count_);
        for (const std::vector<uint8_t>& piece : entries_) w.raw(piece);
        if (header_ == packets::out::ACHIEVEMENT_LIST) w.str("");
    }

private:
    uint16_t header_;
    int32_t count_;
    std::span<const std::vector<uint8_t>> entries_;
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
        if (w.revision() == Revision::Win63) w.i16(ACHIEVEMENT_ENABLED);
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

class UserCreditsComposer : public Composer {
public:
    UserCreditsComposer(User& usr) : Composer(packets::out::USER_CREDITS), credits_(usr.credits()) {}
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

// [str key][int32 n]([str key][str value])*: Arcturus's BubbleAlertComposer: a notification the client words from its key; with a
// message, that one value, or with the values given (display, image, ...).
class BubbleAlertComposer : public Composer {
public:
    using Value = std::pair<std::string_view, std::string_view>;
    BubbleAlertComposer(std::string_view key, std::string_view message) : Composer(packets::out::BUBBLE_ALERT), key_(key) {
        if (!message.empty()) values_.emplace_back("message", message);
    }
    BubbleAlertComposer(std::string_view key, std::span<const Value> values)
        : Composer(packets::out::BUBBLE_ALERT), key_(key), values_(values.begin(), values.end()) {}
protected:
    void body(Writer& w) const override {
        w.str(key_).i32(int32_t(values_.size()));
        for (const auto& [k, v] : values_) w.str(k).str(v);
    }
private:
    std::string_view key_;
    std::vector<Value> values_;
};

}  // namespace hotel
