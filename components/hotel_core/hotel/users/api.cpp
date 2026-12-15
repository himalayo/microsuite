#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/api/services.hpp"
#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/moderation.hpp"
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

void get_user(Hotel& h, const api::Reply& reply, const hotel_users_GetUser& r) {
    const User* u = find(h, r);
    if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
    const std::string name(u->username());
    reply(answer_of(hotel_users_Answer_user_tag, [&](auto& a) {
        a.user = {.id = u->id, .username = const_cast<char*>(name.c_str()), .rank = u->rank().id, .online = u->online(),
                  .room_id = u->room ? u->room->id : 0, .club = u->inventory.club.active(core::now_us() / core::US_PER_S),
                  .can_trade = u->can_trade, .ignore_bots = u->settings.ignore_bots, .ignore_pets = u->settings.ignore_pets,
                  .chat_color = u->settings.chat_color};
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
        case hotel_users_Request_send_perks_tag:
            return to_online(h, reply, c.send_perks.user_id, [](User& u) { send_to(u, UserPerksComposer{u}); });
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::users_api
