#include "hotel/users/achievement_rules.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "core/clock.hpp"
#include "core/config.hpp"
#include "hotel/inventory/club.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

constexpr std::string_view FRIEND_LIST_SIZE = "FriendListSize";
constexpr std::string_view CLUB = "VipHC";  // Arcturus's subscriptions.hc.achievement
constexpr std::string_view FURNI_COUNT = "RoomDecoFurniCount", FURNI_TYPE_COUNT = "RoomDecoFurniTypeCount";
constexpr std::string_view HOSTING = "RoomDecoHosting";
constexpr std::string_view NOTES_LEFT = "NotesLeft", NOTES_RECEIVED = "NotesReceived";
constexpr std::string_view DECO_FLOOR = "RoomDecoFloor", DECO_WALLPAPER = "RoomDecoWallpaper", DECO_LANDSCAPE = "RoomDecoLandscape";
constexpr std::string_view KICK_SEEN = "SelfModKickSeen", MUTE_SEEN = "SelfModMuteSeen", IGNORE_SEEN = "SelfModIgnoreSeen";
constexpr std::string_view LOOKS = "AvatarLooks", MOTTO = "Motto";
constexpr std::string_view RESPECT_GIVEN = "RespectGiven", RESPECT_EARNED = "RespectEarned";
constexpr std::string_view LOGIN = "Login", REGISTRATION = "RegistrationDuration", TRADER_PASS = "TraderPass";
constexpr std::array<std::string_view, 4> MODERATION_SEEN = {"SelfModChatFloodFilterSeen", "SelfModChatHearRangeSeen",
                                                             "SelfModChatScrollSpeedSeen", "SelfModDoorModeSeen"};

// Every achievement progressed here, for the store to keep.
constexpr std::array<std::string_view, 24> PROGRESSED = {
    CLUB,           FRIEND_LIST_SIZE, FURNI_COUNT, FURNI_TYPE_COUNT, HOSTING,   NOTES_LEFT,         NOTES_RECEIVED,
    DECO_FLOOR,     DECO_WALLPAPER,   DECO_LANDSCAPE, KICK_SEEN,     MUTE_SEEN, MODERATION_SEEN[0], MODERATION_SEEN[1],
    MODERATION_SEEN[2], MODERATION_SEEN[3], LOOKS, MOTTO, RESPECT_GIVEN, RESPECT_EARNED, IGNORE_SEEN, LOGIN, REGISTRATION, TRADER_PASS};

// Messenger.checkFriendSizeProgress: 1 while the user has no progress (whatever their friends), then up to their friends, even by 0.
void friend_list_size(Hotel& h, User& user) {
    const int32_t friends = int32_t(h.friends.friend_count(user.id));
    progress_achievement_named(h, user, FRIEND_LIST_SIZE, [friends](const Achievement& a, const User& u) -> std::optional<int32_t> {
        const int32_t progress = u.achievement_progress(a.id);
        if (progress <= 0) return 1;
        if (friends < progress) return std::nullopt;
        return friends - progress;
    });
}

// SubscriptionHabboClub.progressAchievement: up to the club months begun, no progress counting as 0.
void club_months(Hotel& h, User& user) {
    const int32_t months = user.inventory.club.months(core::now_us() / core::US_PER_S);
    progress_achievement_named(h, user, CLUB, [months](const Achievement& a, const User& u) -> std::optional<int32_t> {
        const int32_t n = months - std::max<int32_t>(u.achievement_progress(a.id), 0);
        return n > 0 ? std::optional(n) : std::nullopt;
    });
}

// SecureLoginEvent: the inventory's achievements, the club's (processUnclaimed, then processClubBadge: the second adds nothing
// after the first), then the friends'.
// What the user does meanwhile progresses after these, as Arcturus has done them before it reads another packet.
void on_logged_in(Hotel& h, const UserLoggedIn& e) {
    hold_achievements(h, e.user);
    send_inventory_achievements(h, e.user, [](Hotel& h, User& u) {
        release_achievements(h, u, [&h, &u] {
            club_months(h, u);
            friend_list_size(h, u);
        });
    });
}

void on_club_joined(Hotel& h, const ClubJoined& e) { club_months(h, e.user); }

void on_friendship(Hotel& h, const FriendshipMade& e) {
    friend_list_size(h, e.a);
    friend_list_size(h, e.b);
}

void on_placed(Hotel& h, const FurniturePlaced& e) {
    std::vector<int32_t> kinds;
    int32_t count = 0;
    for (const RoomItem& item : e.room.items) {
        if (item.owner_id != e.owner.id) continue;
        count++;
        if (std::ranges::find(kinds, item.definition_id) == kinds.end()) kinds.push_back(item.definition_id);
    }
    progress_achievement_named(h, e.owner, FURNI_COUNT, up_to(count));
    progress_achievement_named(h, e.owner, FURNI_TYPE_COUNT, up_to(int32_t(kinds.size())));
}

void on_sticky(Hotel& h, const StickyPlaced& e) {
    if (e.room.owner_id == e.author.id) return;
    if (User* owner = h.users.find_by_id(e.room.owner_id)) progress_achievement_named(h, *owner, NOTES_RECEIVED, 1);
    progress_achievement_named(h, e.author, NOTES_LEFT, 1);
}

void on_painted(Hotel& h, const RoomPainted& e) {
    const std::string_view name = e.part == "floor" ? DECO_FLOOR : e.part == "wallpaper" ? DECO_WALLPAPER : DECO_LANDSCAPE;
    progress_achievement_named(h, e.user, name, 1);
}

void on_visitor_left(Hotel& h, const VisitorLeft& e) {
    if (e.room.owner_id == e.visitor.id) return;
    if (User* owner = h.users.find_by_id(e.room.owner_id)) progress_achievement_named(h, *owner, HOSTING, 0);
}

void on_kicked(Hotel& h, const UserKicked& e) { progress_achievement_named(h, e.by, KICK_SEEN, 1); }

void on_muted(Hotel& h, const UserMuted& e) { progress_achievement_named(h, e.by, MUTE_SEEN, 1); }

void on_moderation_seen(Hotel& h, const RoomModerationSeen& e) {
    for (const std::string_view name : MODERATION_SEEN) progress_achievement_named(h, e.user, name, 1);
}

void on_look_saved(Hotel& h, const LookSaved& e) { progress_achievement_named(h, e.user, LOOKS, 1); }

void on_motto_saved(Hotel& h, const MottoSaved& e) { progress_achievement_named(h, e.user, MOTTO, 1); }

// Habbo.respect: the giver's, then the target's.
void on_respect(Hotel& h, const RespectGiven& e) {
    progress_achievement_named(h, e.by, RESPECT_GIVEN, 1);
    progress_achievement_named(h, e.target, RESPECT_EARNED, 1);
}

void on_ignored(Hotel& h, const UserIgnored& e) { progress_achievement_named(h, e.by, IGNORE_SEEN, 1); }

// UsernameEvent: the login counted (the first, or a day after the last, when the streak is unbroken), the days since the account was
// made, the trader's pass (once), then what was queued while the user was offline. Arcturus's calendar and targeted offer are off in its
// default settings, and not kept here.
void on_named(Hotel& h, const UserNamed& e) {
    User& u = e.user;
    const int64_t now = core::now_us() / core::US_PER_S;
    progress_achievement_named(h, u, LOGIN, [&h, now](const Achievement& a, const User& user) -> std::optional<int32_t> {
        const int32_t progress = user.achievement_progress(a.id);
        if (progress < 0) return 1;
        User* u = h.users.find_by_id(user.id);
        if (!u || (now - u->online_before_s) / 86400 != 1) return std::nullopt;  // the same day, or a break: no more
        const bool streak = progress == u->login_streak;
        u->login_streak++;
        u->mark_saved();
        return streak ? std::optional(1) : std::nullopt;
    });
    progress_achievement_named(h, u, REGISTRATION, [now](const Achievement& a, const User& user) -> std::optional<int32_t> {
        const int32_t progress = user.achievement_progress(a.id);
        if (progress < 0) return 0;
        const int32_t days = int32_t((now - user.created_s) / 86400) - progress;
        return days > 0 ? std::optional(days) : std::nullopt;
    });
    progress_achievement_named(h, u, TRADER_PASS, [](const Achievement& a, const User& user) -> std::optional<int32_t> {
        return user.achievement_progress(a.id) < 0 ? std::optional(1) : std::nullopt;
    });
    std::vector<std::pair<std::string, int32_t>> queued = std::move(u.achievement_queue);
    u.achievement_queue.clear();
    if (!queued.empty()) u.mark_saved();
    for (const auto& [name, amount] : queued) progress_achievement_named(h, u, name, amount);
}

}  // namespace

void listen_achievement_rules(Hotel& h) {
    h.achievements.keep(PROGRESSED);
    h.events.listen<UserLoggedIn>(on_logged_in);
    h.events.listen<ClubJoined>(on_club_joined);
    h.events.listen<FriendshipMade>(on_friendship);
    h.rooms.events.listen<FurniturePlaced>(on_placed);
    h.rooms.events.listen<StickyPlaced>(on_sticky);
    h.rooms.events.listen<RoomPainted>(on_painted);
    h.rooms.events.listen<VisitorLeft>(on_visitor_left);
    h.rooms.events.listen<UserKicked>(on_kicked);
    h.rooms.events.listen<UserMuted>(on_muted);
    h.events.listen<RoomModerationSeen>(on_moderation_seen);
    h.events.listen<LookSaved>(on_look_saved);
    h.events.listen<MottoSaved>(on_motto_saved);
    h.events.listen<RespectGiven>(on_respect);
    h.events.listen<UserIgnored>(on_ignored);
    h.events.listen<UserNamed>(on_named);
}

}  // namespace hotel
