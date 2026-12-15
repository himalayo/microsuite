#include <algorithm>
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

namespace {

hotel_api_Answer answer_of(pb_size_t which, auto fill) {
    hotel_api_Answer a = hotel_api_Answer_init_zero;
    a.which_module = hotel_api_Answer_users_tag;
    a.module.users.which_result = which;
    fill(a.module.users.result);
    return a;
}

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

User* find(Hotel& h, const hotel_users_GetUser& r) {
    for (User& u : h.users) {
        if (u.id <= 0) continue;
        const bool match = r.which_by == hotel_users_GetUser_user_id_tag ? u.id == r.by.user_id
                           : r.which_by == hotel_users_GetUser_username_tag && r.by.username ? text::iequals(u.username(), r.by.username)
                                                                                              : false;
        if (!match || (r.online && !u.online()) || (r.room_id && (!u.room || u.room->id != r.room_id))) continue;
        return &u;
    }
    return nullptr;
}

char* text_of(const std::string& s) { return const_cast<char*>(s.c_str()); }

// A user as the API gives one; its strings point into the user, and into rank_name, which must outlive it.
hotel_users_User user_of(const User& u, const std::string& rank_name) {
    return {.id = u.id, .username = text_of(u.username()), .rank = u.rank().id, .online = u.online(),
            .room_id = u.room ? u.room->id : 0, .club = u.inventory.club.active(core::now_us() / core::US_PER_S),
            .can_trade = u.can_trade, .ignore_bots = u.settings.ignore_bots, .ignore_pets = u.settings.ignore_pets,
            .chat_color = u.settings.chat_color, .rank_name = text_of(rank_name), .look = text_of(u.look()),
            .gender = text_of(u.gender()), .motto = text_of(u.motto())};
}

void get_user(Hotel& h, const api::Reply& reply, const hotel_users_GetUser& r) {
    const User* u = find(h, r);
    if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
    const std::string rank_name(u->rank().name);
    reply(answer_of(hotel_users_Answer_user_tag, [&](auto& a) { a.user = user_of(*u, rank_name); }));
}

// To every online user, as Arcturus's :ha (StaffAlertWithLinkComposer, Nitro's ModeratorMessage), or plain (GenericAlertComposer).
void alert_all(Hotel& h, const api::Reply& reply, const hotel_users_AlertAll& r) {
    const std::string text = r.text ? r.text : "", link = r.link ? r.link : "";
    for (User& u : h.users)
        if (u.id > 0 && u.online() && r.plain) send_to(u, GenericAlertComposer{text});
        else if (u.id > 0 && u.online()) send_to(u, ModeratorMessageComposer{text, link});
    reply.status(hotel_api_Status_OK);
}

void disconnect_user(Hotel& h, const api::Reply& reply, const hotel_users_Disconnect& r) {
    const User* u = h.users.find_by_id(r.user_id);
    Connection* c = u && u->online() ? connection_of(*u) : nullptr;
    if (!c) return reply.status(hotel_api_Status_NOT_FOUND);
    disconnect(*c);
    reply.status(hotel_api_Status_OK);
}

void list_online(Hotel& h, const api::Reply& reply, const hotel_users_ListOnline& r) {
    std::vector<const User*> found;
    for (const User& u : h.users)
        if (u.id > 0 && u.online() && u.rank().id >= r.min_rank) found.push_back(&u);
    std::ranges::sort(found, {}, &User::id);
    std::vector<std::string> rank_names;
    rank_names.reserve(found.size());
    std::vector<hotel_users_User> users;
    for (const User* u : found) users.push_back(user_of(*u, rank_names.emplace_back(u->rank().name)));
    reply(answer_of(hotel_users_Answer_users_tag, [&](auto& a) {
        a.users.users_count = pb_size_t(users.size());
        a.users.users = users.data();
    }));
}

void set_look(Hotel& h, const api::Reply& reply, const hotel_users_SetLook& r) {
    User* u = h.users.find_by_id(r.user_id);
    if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
    const std::string_view look = r.look ? r.look : "", gender = r.gender ? r.gender : "";
    if (look.empty() || look.size() > MAX_LOOK || (!gender.empty() && gender != "M" && gender != "F"))
        return reply.status(hotel_api_Status_BAD_REQUEST);
    u->set_look(look);
    if (!gender.empty()) u->set_gender(gender);
    if (!u->online()) return reply.status(hotel_api_Status_OK);
    if (r.told == hotel_users_SetLook_Told_USER_DATA) send_to(*u, UserDataComposer{*u});
    else send_to(*u, UpdateLookComposer{*u});
    // The room shown them, as Arcturus's :faceless and :mimic do (RoomUserDataComposer): not LookSaved, which is the wardrobe's, and
    // counts towards its achievement.
    if (const RoomUnit* unit = u->room ? u->room->unit_of(*u) : nullptr) send_room(*u->room, RoomUserDataComposer{unit->id, *u});
    reply.status(hotel_api_Status_OK);
}

void describe(Hotel& h, const api::Reply& reply, const hotel_users_Describe& r) {
    hotel_users_GetUser by = hotel_users_GetUser_init_zero;
    by.which_by = r.which_by == hotel_users_Describe_username_tag ? hotel_users_GetUser_username_tag : hotel_users_GetUser_user_id_tag;
    if (r.which_by == hotel_users_Describe_username_tag) by.by.username = r.by.username;
    else by.by.user_id = r.by.user_id;
    const User* u = find(h, by);
    if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
    const int64_t now_s = core::now_us() / core::US_PER_S, to_unix = core::unix_offset_s();
    const std::string rank_name(u->rank().name);
    std::vector<hotel_users_Currency> currencies;
    for (const int32_t type : DEFAULT_CURRENCIES) currencies.push_back({type, u->currency(type)});
    const std::string none;
    reply(answer_of(hotel_users_Answer_details_tag, [&](auto& a) {
        hotel_users_Details& d = a.details;
        d.has_user = true;
        d.user = user_of(*u, rank_name);
        d.achievement_score = u->achievement_score();
        d.total_bans = u->moderation.bans;
        d.banned = u->moderation.banned(now_s);
        d.ban_reason = text_of(u->moderation.ban_reason);
        d.banned_until_s = u->moderation.banned_until_s ? u->moderation.banned_until_s + to_unix : 0;
        d.credits = u->credits();
        d.currencies_count = pb_size_t(currencies.size());
        d.currencies = currencies.data();
        d.room_name = text_of(u->room ? u->room->name : none);
        d.respect_left = int32_t(u->respect_points_to_give());
        d.pet_respect_left = int32_t(u->pet_respect_points_to_give());
        d.created_s = u->created_s + to_unix;
        d.last_online_s = u->last_online_s + to_unix;
    }));
}

void has_permission(Hotel& h, const api::Reply& reply, const hotel_users_HasPermission& r) {
    const User* u = h.users.find_by_id(r.user_id);
    if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
    const std::string_view name = r.permission ? r.permission : "";
    bool allowed = false;
    for (const auto& [permission, field] : PERMISSIONS)
        if (permission == name) allowed = u->rank().*field == Access::Yes;
    reply(answer_of(hotel_users_Answer_allowed_tag, [&](auto& a) { a.allowed.allowed = allowed; }));
}

void set_user(Hotel& h, const api::Reply& reply, const hotel_users_SetUser& r) {
    User* u = h.users.find_by_id(r.user_id);
    if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
    if (r.has_ignore_bots) u->settings.ignore_bots = r.ignore_bots;
    if (r.has_ignore_pets) u->settings.ignore_pets = r.ignore_pets;
    if (r.has_can_trade) u->can_trade = r.can_trade;
    u->mark_saved();
    reply.status(hotel_api_Status_OK);
}

// The user, online, given to what is sent them; NOT_FOUND when they are not.
template <typename F>
void to_online(Hotel& h, const api::Reply& reply, int32_t user_id, F f) {
    User* u = h.users.find_by_id(user_id);
    if (!u || !u->online()) return reply.status(hotel_api_Status_NOT_FOUND);
    f(*u);
    reply.status(hotel_api_Status_OK);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_users_Request& request) {
    const auto& c = request.call;
    switch (request.which_call) {
        case hotel_users_Request_get_user_tag: return get_user(h, reply, c.get_user);
        case hotel_users_Request_has_permission_tag: return has_permission(h, reply, c.has_permission);
        case hotel_users_Request_set_user_tag: return set_user(h, reply, c.set_user);
        case hotel_users_Request_count_online_tag: {
            int32_t n = 0;
            for (const User& u : h.users) n += u.id > 0 && u.online();
            return reply(answer_of(hotel_users_Answer_count_tag, [n](auto& a) { a.count.count = n; }));
        }
        case hotel_users_Request_alert_tag:
            return to_online(h, reply, c.alert.user_id, [&](User& u) { alert(u, c.alert.text ? c.alert.text : ""); });
        case hotel_users_Request_show_messages_tag:
            return to_online(h, reply, c.show_messages.user_id, [&](User& u) {
                std::vector<std::string> messages;
                for (pb_size_t i = 0; i < c.show_messages.messages_count; i++)
                    messages.emplace_back(c.show_messages.messages[i] ? c.show_messages.messages[i] : "");
                send_to(u, MessagesForYouComposer{std::move(messages)});
            });
        case hotel_users_Request_alert_all_tag: return alert_all(h, reply, c.alert_all);
        case hotel_users_Request_disconnect_tag: return disconnect_user(h, reply, c.disconnect);
        case hotel_users_Request_list_online_tag: return list_online(h, reply, c.list_online);
        case hotel_users_Request_set_look_tag: return set_look(h, reply, c.set_look);
        case hotel_users_Request_describe_tag: return describe(h, reply, c.describe);
        case hotel_users_Request_send_perks_tag:
            return to_online(h, reply, c.send_perks.user_id, [](User& u) { send_to(u, UserPerksComposer{u}); });
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::users_api
