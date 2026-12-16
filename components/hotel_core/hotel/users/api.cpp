#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/api/services.hpp"
#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/appearance.hpp"
#include "hotel/users/composers.hpp"

namespace hotel::users_api {

namespace msg = api::users;

namespace {

// Arcturus's acc_ permissions, as the rank has them (hotel/common/permissions.hpp).
constexpr std::pair<std::string_view, Access Rank::*> PERMISSIONS[] = {
    {"acc_ambassador", &Rank::ambassador},
    {"acc_infinite_friends", &Rank::infinite_friends},
    {"acc_anyroomowner", &Rank::any_room_owner},
    {"acc_enteranyroom", &Rank::enter_any_room},
    {"acc_fullrooms", &Rank::full_rooms},
    {"acc_chat_no_flood", &Rank::chat_no_flood},
    {"acc_chat_no_limit", &Rank::chat_no_limit},
    {"acc_chat_no_filter", &Rank::chat_no_filter},
    {"acc_nomute", &Rank::no_mute},
    {"acc_see_whispers", &Rank::see_whispers},
    {"acc_catalog_ids", &Rank::catalog_ids},
    {"acc_infinite_credits", &Rank::infinite_credits},
    {"acc_infinite_points", &Rank::infinite_points},
    {"acc_helper_use_guide_tool", &Rank::helper_use_guide_tool},
    {"acc_helper_give_guide_tours", &Rank::helper_give_guide_tours},
    {"acc_helper_judge_chat_reviews", &Rank::helper_judge_chat_reviews},
    {"acc_floorplan_editor", &Rank::floorplan_editor},
    {"acc_camera", &Rank::camera},
    {"acc_unkickable", &Rank::unkickable},
    {"acc_moverotate", &Rank::move_rotate},
    {"acc_placefurni", &Rank::place_furni},
    {"acc_enable_others", &Rank::enable_others},
    {"acc_empty_others", &Rank::empty_others},
    {"acc_unlimited_pets", &Rank::unlimited_pets},
    {"acc_unlimited_bots", &Rank::unlimited_bots},
    {"acc_trade_anywhere", &Rank::trade_anywhere},
    {"acc_ads_background", &Rank::ads_background},
    {"acc_anychatcolor", &Rank::any_chat_color},
    {"acc_guild_admin", &Rank::guild_admin},
    {"acc_staff_pick", &Rank::staff_pick},
    {"acc_supporttool", &Rank::support_tool},
    {"acc_modtool_ticket_q", &Rank::modtool_ticket_q},
    {"acc_modtool_user_logs", &Rank::modtool_user_logs},
    {"acc_modtool_user_alert", &Rank::modtool_user_alert},
    {"acc_modtool_user_kick", &Rank::modtool_user_kick},
    {"acc_modtool_user_ban", &Rank::modtool_user_ban},
    {"acc_modtool_room_info", &Rank::modtool_room_info},
    {"acc_modtool_room_logs", &Rank::modtool_room_logs},
};

// By id or name (any case), and only online, or in a room, when asked.
User* find(Hotel& h, std::optional<int32_t> id, const std::optional<std::string>& name, bool online = false, int32_t room_id = 0) {
    for (User& u : h.users) {
        if (u.id <= 0) continue;
        const bool match = id ? u.id == *id : name && text::iequals(u.username(), *name);
        if (!match || (online && !u.online()) || (room_id && (!u.room || u.room->id != room_id))) continue;
        return &u;
    }
    return nullptr;
}

// A user as the API gives one.
msg::User user_of(const User& u) {
    return {.id = u.id, .username = u.username(), .rank = u.rank().id, .online = u.online(), .room_id = u.room ? u.room->id : 0,
            .club = u.inventory.club.active(core::now_us() / core::US_PER_S), .can_trade = u.can_trade,
            .ignore_bots = u.settings.ignore_bots, .ignore_pets = u.settings.ignore_pets, .chat_color = u.settings.chat_color,
            .rank_name = std::string(u.rank().name), .look = std::string(u.look()), .gender = std::string(u.gender()),
            .motto = std::string(u.motto())};
}

// The user, online, given to what is sent them, then OK; NOT_FOUND when they are not.
template <typename F>
void to_online(Hotel& h, const api::Answer<msg::Done>& answer, int32_t user_id, F f) {
    User* u = h.users.find_by_id(user_id);
    if (!u || !u->online()) return answer.status(api::Status::NOT_FOUND);
    f(*u);
    answer({});
}

}  // namespace

void get_user(Hotel& h, const msg::GetUser& r, api::Answer<msg::User> answer) {
    const User* u = find(h, r.user_id, r.username, r.online, r.room_id);
    if (!u) return answer.status(api::Status::NOT_FOUND);
    answer(user_of(*u));
}

void has_permission(Hotel& h, const msg::HasPermission& r, api::Answer<msg::Allowed> answer) {
    const User* u = h.users.find_by_id(r.user_id);
    if (!u) return answer.status(api::Status::NOT_FOUND);
    bool allowed = false;
    for (const auto& [permission, field] : PERMISSIONS)
        if (permission == r.permission) allowed = u->rank().*field == Access::Yes;
    answer({.allowed = allowed});
}

void set_user(Hotel& h, const msg::SetUser& r, api::Answer<msg::Done> answer) {
    User* u = h.users.find_by_id(r.user_id);
    if (!u) return answer.status(api::Status::NOT_FOUND);
    if (r.ignore_bots) u->settings.ignore_bots = *r.ignore_bots;
    if (r.ignore_pets) u->settings.ignore_pets = *r.ignore_pets;
    if (r.can_trade) u->can_trade = *r.can_trade;
    u->mark_saved();
    answer({});
}

void count_online(Hotel& h, const msg::CountOnline&, api::Answer<msg::Count> answer) {
    int32_t n = 0;
    for (const User& u : h.users) n += u.id > 0 && u.online();
    answer({.count = n});
}

void alert(Hotel& h, const msg::Alert& r, api::Answer<msg::Done> answer) {
    to_online(h, answer, r.user_id, [&](User& u) { hotel::alert(u, r.text); });
}

void show_messages(Hotel& h, const msg::ShowMessages& r, api::Answer<msg::Done> answer) {
    to_online(h, answer, r.user_id, [&](User& u) { send_to(u, MessagesForYouComposer{r.messages}); });
}

void send_perks(Hotel& h, const msg::SendPerks& r, api::Answer<msg::Done> answer) {
    to_online(h, answer, r.user_id, [](User& u) { send_to(u, UserPerksComposer{u}); });
}

// To every online user, as Arcturus's :ha (StaffAlertWithLinkComposer, Nitro's ModeratorMessage), or plain (GenericAlertComposer).
void alert_all(Hotel& h, const msg::AlertAll& r, api::Answer<msg::Done> answer) {
    for (User& u : h.users)
        if (u.id > 0 && u.online() && r.plain) send_to(u, GenericAlertComposer{r.text});
        else if (u.id > 0 && u.online()) send_to(u, ModeratorMessageComposer{r.text, r.link});
    answer({});
}

void disconnect(Hotel& h, const msg::Disconnect& r, api::Answer<msg::Done> answer) {
    const User* u = h.users.find_by_id(r.user_id);
    Connection* c = u && u->online() ? connection_of(*u) : nullptr;
    if (!c) return answer.status(api::Status::NOT_FOUND);
    hotel::disconnect(*c);
    answer({});
}

void list_online(Hotel& h, const msg::ListOnline& r, api::Answer<msg::Users> answer) {
    std::vector<const User*> found;
    for (const User& u : h.users)
        if (u.id > 0 && u.online() && u.rank().id >= r.min_rank) found.push_back(&u);
    std::ranges::sort(found, {}, &User::id);
    msg::Users users;
    for (const User* u : found) users.users.push_back(user_of(*u));
    answer(users);
}

void set_look(Hotel& h, const msg::SetLook& r, api::Answer<msg::Done> answer) {
    User* u = h.users.find_by_id(r.user_id);
    if (!u) return answer.status(api::Status::NOT_FOUND);
    if (r.look.empty() || r.look.size() > MAX_LOOK || (!r.gender.empty() && r.gender != "M" && r.gender != "F"))
        return answer.status(api::Status::BAD_REQUEST);
    u->set_look(r.look);
    if (!r.gender.empty()) u->set_gender(r.gender);
    if (!u->online()) return answer({});
    if (r.told == msg::SetLook::Told::USER_DATA) send_to(*u, UserDataComposer{*u});
    else send_to(*u, UpdateLookComposer{*u});
    // The room shown them, as Arcturus's :faceless and :mimic do (RoomUserDataComposer): not LookSaved, which is the wardrobe's, and
    // counts towards its achievement.
    if (const RoomUnit* unit = u->room ? u->room->unit_of(*u) : nullptr) send_room(*u->room, RoomUserDataComposer{unit->id, *u});
    answer({});
}

void describe(Hotel& h, const msg::Describe& r, api::Answer<msg::Details> answer) {
    const User* u = find(h, r.user_id, r.username);
    if (!u) return answer.status(api::Status::NOT_FOUND);
    const int64_t now_s = core::now_us() / core::US_PER_S, to_unix = core::unix_offset_s();
    msg::Details d{.user = user_of(*u),
                   .achievement_score = u->achievement_score(),
                   .total_bans = u->moderation.bans,
                   .banned = u->moderation.banned(now_s),
                   .ban_reason = u->moderation.ban_reason,
                   .banned_until_s = u->moderation.banned_until_s ? u->moderation.banned_until_s + to_unix : 0,
                   .credits = u->credits(),
                   .currencies = {},
                   .room_name = u->room ? u->room->name : "",
                   .respect_left = int32_t(u->respect_points_to_give()),
                   .pet_respect_left = int32_t(u->pet_respect_points_to_give()),
                   .created_s = u->created_s + to_unix,
                   .last_online_s = u->last_online_s + to_unix};
    for (const int32_t type : DEFAULT_CURRENCIES) d.currencies.push_back({.type = type, .amount = u->currency(type)});
    answer(d);
}

}  // namespace hotel::users_api
