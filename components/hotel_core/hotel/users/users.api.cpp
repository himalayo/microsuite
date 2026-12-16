// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/users/users.proto: change the .proto, not this.

#include "hotel/users/users.api.hpp"

namespace hotel::api::users {

void to_pb(const Done& m, hotel_users_Done& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Done from_pb(const hotel_users_Done& p) {
    (void)p;
    Done m;
    return m;
}

void to_pb(const Nothing& m, hotel_users_Nothing& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Nothing from_pb(const hotel_users_Nothing& p) {
    (void)p;
    Nothing m;
    return m;
}

void to_pb(const GetUser& m, hotel_users_GetUser& p, Arena& arena) {
    (void)arena;
    p.online = m.online;
    p.room_id = m.room_id;
    if (m.user_id) {
        p.which_by = hotel_users_GetUser_user_id_tag;
        p.by.user_id = *m.user_id;
    } else if (m.username) {
        p.which_by = hotel_users_GetUser_username_tag;
        p.by.username = pb::str(*m.username);
    }
}

GetUser from_pb(const hotel_users_GetUser& p) {
    GetUser m;
    m.online = p.online;
    m.room_id = p.room_id;
    switch (p.which_by) {
        case hotel_users_GetUser_user_id_tag: m.user_id = p.by.user_id; break;
        case hotel_users_GetUser_username_tag: m.username = pb::str(p.by.username); break;
        default: break;
    }
    return m;
}

void to_pb(const User& m, hotel_users_User& p, Arena& arena) {
    (void)arena;
    p.id = m.id;
    p.username = pb::str(m.username);
    p.rank = m.rank;
    p.online = m.online;
    p.room_id = m.room_id;
    p.club = m.club;
    p.can_trade = m.can_trade;
    p.ignore_bots = m.ignore_bots;
    p.ignore_pets = m.ignore_pets;
    p.chat_color = m.chat_color;
    p.rank_name = pb::str(m.rank_name);
    p.look = pb::str(m.look);
    p.gender = pb::str(m.gender);
    p.motto = pb::str(m.motto);
}

User from_pb(const hotel_users_User& p) {
    User m;
    m.id = p.id;
    m.username = pb::str(p.username);
    m.rank = p.rank;
    m.online = p.online;
    m.room_id = p.room_id;
    m.club = p.club;
    m.can_trade = p.can_trade;
    m.ignore_bots = p.ignore_bots;
    m.ignore_pets = p.ignore_pets;
    m.chat_color = p.chat_color;
    m.rank_name = pb::str(p.rank_name);
    m.look = pb::str(p.look);
    m.gender = pb::str(p.gender);
    m.motto = pb::str(p.motto);
    return m;
}

void to_pb(const Users& m, hotel_users_Users& p, Arena& arena) {
    p.users_count = pb_size_t(m.users.size());
    p.users = arena.array<hotel_users_User>(m.users.size());
    for (size_t i = 0; i < m.users.size(); i++)
        to_pb(m.users[i], p.users[i], arena);
}

Users from_pb(const hotel_users_Users& p) {
    Users m;
    m.users.reserve(p.users_count);
    for (pb_size_t i = 0; i < p.users_count; i++) m.users.push_back(from_pb(p.users[i]));
    return m;
}

void to_pb(const HasPermission& m, hotel_users_HasPermission& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.permission = pb::str(m.permission);
}

HasPermission from_pb(const hotel_users_HasPermission& p) {
    HasPermission m;
    m.user_id = p.user_id;
    m.permission = pb::str(p.permission);
    return m;
}

void to_pb(const Allowed& m, hotel_users_Allowed& p, Arena& arena) {
    (void)arena;
    p.allowed = m.allowed;
}

Allowed from_pb(const hotel_users_Allowed& p) {
    Allowed m;
    m.allowed = p.allowed;
    return m;
}

void to_pb(const SetUser& m, hotel_users_SetUser& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    if (m.ignore_bots) {
        p.has_ignore_bots = true;
        p.ignore_bots = *m.ignore_bots;
    }
    if (m.ignore_pets) {
        p.has_ignore_pets = true;
        p.ignore_pets = *m.ignore_pets;
    }
    if (m.can_trade) {
        p.has_can_trade = true;
        p.can_trade = *m.can_trade;
    }
}

SetUser from_pb(const hotel_users_SetUser& p) {
    SetUser m;
    m.user_id = p.user_id;
    if (p.has_ignore_bots) m.ignore_bots = p.ignore_bots;
    if (p.has_ignore_pets) m.ignore_pets = p.ignore_pets;
    if (p.has_can_trade) m.can_trade = p.can_trade;
    return m;
}

void to_pb(const CountOnline& m, hotel_users_CountOnline& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

CountOnline from_pb(const hotel_users_CountOnline& p) {
    (void)p;
    CountOnline m;
    return m;
}

void to_pb(const Count& m, hotel_users_Count& p, Arena& arena) {
    (void)arena;
    p.count = m.count;
}

Count from_pb(const hotel_users_Count& p) {
    Count m;
    m.count = p.count;
    return m;
}

void to_pb(const Alert& m, hotel_users_Alert& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.text = pb::str(m.text);
}

Alert from_pb(const hotel_users_Alert& p) {
    Alert m;
    m.user_id = p.user_id;
    m.text = pb::str(p.text);
    return m;
}

void to_pb(const ShowMessages& m, hotel_users_ShowMessages& p, Arena& arena) {
    p.user_id = m.user_id;
    p.messages_count = pb_size_t(m.messages.size());
    p.messages = arena.array<char*>(m.messages.size());
    for (size_t i = 0; i < m.messages.size(); i++)
        p.messages[i] = pb::str(m.messages[i]);
}

ShowMessages from_pb(const hotel_users_ShowMessages& p) {
    ShowMessages m;
    m.user_id = p.user_id;
    m.messages.reserve(p.messages_count);
    for (pb_size_t i = 0; i < p.messages_count; i++) m.messages.push_back(pb::str(p.messages[i]));
    return m;
}

void to_pb(const SendPerks& m, hotel_users_SendPerks& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

SendPerks from_pb(const hotel_users_SendPerks& p) {
    SendPerks m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const AlertAll& m, hotel_users_AlertAll& p, Arena& arena) {
    (void)arena;
    p.text = pb::str(m.text);
    p.link = pb::str(m.link);
    p.plain = m.plain;
}

AlertAll from_pb(const hotel_users_AlertAll& p) {
    AlertAll m;
    m.text = pb::str(p.text);
    m.link = pb::str(p.link);
    m.plain = p.plain;
    return m;
}

void to_pb(const Disconnect& m, hotel_users_Disconnect& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

Disconnect from_pb(const hotel_users_Disconnect& p) {
    Disconnect m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const ListOnline& m, hotel_users_ListOnline& p, Arena& arena) {
    (void)arena;
    p.min_rank = m.min_rank;
}

ListOnline from_pb(const hotel_users_ListOnline& p) {
    ListOnline m;
    m.min_rank = p.min_rank;
    return m;
}

void to_pb(const SetLook& m, hotel_users_SetLook& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.look = pb::str(m.look);
    p.gender = pb::str(m.gender);
    p.told = hotel_users_SetLook_Told(m.told);
}

SetLook from_pb(const hotel_users_SetLook& p) {
    SetLook m;
    m.user_id = p.user_id;
    m.look = pb::str(p.look);
    m.gender = pb::str(p.gender);
    m.told = SetLook::Told(p.told);
    return m;
}

void to_pb(const Describe& m, hotel_users_Describe& p, Arena& arena) {
    (void)arena;
    if (m.user_id) {
        p.which_by = hotel_users_Describe_user_id_tag;
        p.by.user_id = *m.user_id;
    } else if (m.username) {
        p.which_by = hotel_users_Describe_username_tag;
        p.by.username = pb::str(*m.username);
    }
}

Describe from_pb(const hotel_users_Describe& p) {
    Describe m;
    switch (p.which_by) {
        case hotel_users_Describe_user_id_tag: m.user_id = p.by.user_id; break;
        case hotel_users_Describe_username_tag: m.username = pb::str(p.by.username); break;
        default: break;
    }
    return m;
}

void to_pb(const Currency& m, hotel_users_Currency& p, Arena& arena) {
    (void)arena;
    p.type = m.type;
    p.amount = m.amount;
}

Currency from_pb(const hotel_users_Currency& p) {
    Currency m;
    m.type = p.type;
    m.amount = p.amount;
    return m;
}

void to_pb(const Details& m, hotel_users_Details& p, Arena& arena) {
    p.has_user = true;
    to_pb(m.user, p.user, arena);
    p.achievement_score = m.achievement_score;
    p.total_bans = m.total_bans;
    p.banned = m.banned;
    p.ban_reason = pb::str(m.ban_reason);
    p.banned_until_s = m.banned_until_s;
    p.credits = m.credits;
    p.currencies_count = pb_size_t(m.currencies.size());
    p.currencies = arena.array<hotel_users_Currency>(m.currencies.size());
    for (size_t i = 0; i < m.currencies.size(); i++)
        to_pb(m.currencies[i], p.currencies[i], arena);
    p.room_name = pb::str(m.room_name);
    p.respect_left = m.respect_left;
    p.pet_respect_left = m.pet_respect_left;
    p.created_s = m.created_s;
    p.last_online_s = m.last_online_s;
}

Details from_pb(const hotel_users_Details& p) {
    Details m;
    if (p.has_user) m.user = from_pb(p.user);
    m.achievement_score = p.achievement_score;
    m.total_bans = p.total_bans;
    m.banned = p.banned;
    m.ban_reason = pb::str(p.ban_reason);
    m.banned_until_s = p.banned_until_s;
    m.credits = p.credits;
    m.currencies.reserve(p.currencies_count);
    for (pb_size_t i = 0; i < p.currencies_count; i++) m.currencies.push_back(from_pb(p.currencies[i]));
    m.room_name = pb::str(p.room_name);
    m.respect_left = p.respect_left;
    m.pet_respect_left = p.pet_respect_left;
    m.created_s = p.created_s;
    m.last_online_s = p.last_online_s;
    return m;
}

bool Api::get_user(const GetUser& request, Then<User> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_get_user_tag;
    to_pb(request, r.module.users.call.get_user, arena);
    return pb::call<User>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<User> {
        if (a.which_module != hotel_api_Answer_users_tag || a.module.users.which_result != hotel_users_Answer_user_tag)
            return std::nullopt;
        return from_pb(a.module.users.result.user);
    });
}

bool Api::has_permission(const HasPermission& request, Then<Allowed> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_has_permission_tag;
    to_pb(request, r.module.users.call.has_permission, arena);
    return pb::call<Allowed>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Allowed> {
        if (a.which_module != hotel_api_Answer_users_tag || a.module.users.which_result != hotel_users_Answer_allowed_tag)
            return std::nullopt;
        return from_pb(a.module.users.result.allowed);
    });
}

bool Api::set_user(const SetUser& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_set_user_tag;
    to_pb(request, r.module.users.call.set_user, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::count_online(const CountOnline& request, Then<Count> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_count_online_tag;
    to_pb(request, r.module.users.call.count_online, arena);
    return pb::call<Count>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Count> {
        if (a.which_module != hotel_api_Answer_users_tag || a.module.users.which_result != hotel_users_Answer_count_tag)
            return std::nullopt;
        return from_pb(a.module.users.result.count);
    });
}

bool Api::alert(const Alert& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_alert_tag;
    to_pb(request, r.module.users.call.alert, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::show_messages(const ShowMessages& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_show_messages_tag;
    to_pb(request, r.module.users.call.show_messages, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::send_perks(const SendPerks& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_send_perks_tag;
    to_pb(request, r.module.users.call.send_perks, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::alert_all(const AlertAll& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_alert_all_tag;
    to_pb(request, r.module.users.call.alert_all, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::disconnect(const Disconnect& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_disconnect_tag;
    to_pb(request, r.module.users.call.disconnect, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::list_online(const ListOnline& request, Then<Users> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_list_online_tag;
    to_pb(request, r.module.users.call.list_online, arena);
    return pb::call<Users>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Users> {
        if (a.which_module != hotel_api_Answer_users_tag || a.module.users.which_result != hotel_users_Answer_users_tag)
            return std::nullopt;
        return from_pb(a.module.users.result.users);
    });
}

bool Api::set_look(const SetLook& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_set_look_tag;
    to_pb(request, r.module.users.call.set_look, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::describe(const Describe& request, Then<Details> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = hotel_users_Request_describe_tag;
    to_pb(request, r.module.users.call.describe, arena);
    return pb::call<Details>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Details> {
        if (a.which_module != hotel_api_Answer_users_tag || a.module.users.which_result != hotel_users_Answer_details_tag)
            return std::nullopt;
        return from_pb(a.module.users.result.details);
    });
}

void Api::dispatch(const hotel_users_Event& event) const {
    (void)event;  // it sends none yet
}

}  // namespace hotel::api::users

namespace hotel::users_api {

namespace {

void put_user(const ::hotel::api::users::User& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_users_tag;
    a.module.users.which_result = hotel_users_Answer_user_tag;
    to_pb(value, a.module.users.result.user, arena);
}

void put_allowed(const ::hotel::api::users::Allowed& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_users_tag;
    a.module.users.which_result = hotel_users_Answer_allowed_tag;
    to_pb(value, a.module.users.result.allowed, arena);
}

void put_count(const ::hotel::api::users::Count& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_users_tag;
    a.module.users.which_result = hotel_users_Answer_count_tag;
    to_pb(value, a.module.users.result.count, arena);
}

void put_users(const ::hotel::api::users::Users& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_users_tag;
    a.module.users.which_result = hotel_users_Answer_users_tag;
    to_pb(value, a.module.users.result.users, arena);
}

void put_details(const ::hotel::api::users::Details& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_users_tag;
    a.module.users.which_result = hotel_users_Answer_details_tag;
    to_pb(value, a.module.users.result.details, arena);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_users_Request& request) {
    switch (request.which_call) {
        case hotel_users_Request_get_user_tag:
            return get_user(h, ::hotel::api::users::from_pb(request.call.get_user), api::Answer<::hotel::api::users::User>(reply, put_user));
        case hotel_users_Request_has_permission_tag:
            return has_permission(h, ::hotel::api::users::from_pb(request.call.has_permission), api::Answer<::hotel::api::users::Allowed>(reply, put_allowed));
        case hotel_users_Request_set_user_tag:
            return set_user(h, ::hotel::api::users::from_pb(request.call.set_user), api::Answer<::hotel::api::users::Done>(reply, nullptr));
        case hotel_users_Request_count_online_tag:
            return count_online(h, ::hotel::api::users::from_pb(request.call.count_online), api::Answer<::hotel::api::users::Count>(reply, put_count));
        case hotel_users_Request_alert_tag:
            return alert(h, ::hotel::api::users::from_pb(request.call.alert), api::Answer<::hotel::api::users::Done>(reply, nullptr));
        case hotel_users_Request_show_messages_tag:
            return show_messages(h, ::hotel::api::users::from_pb(request.call.show_messages), api::Answer<::hotel::api::users::Done>(reply, nullptr));
        case hotel_users_Request_send_perks_tag:
            return send_perks(h, ::hotel::api::users::from_pb(request.call.send_perks), api::Answer<::hotel::api::users::Done>(reply, nullptr));
        case hotel_users_Request_alert_all_tag:
            return alert_all(h, ::hotel::api::users::from_pb(request.call.alert_all), api::Answer<::hotel::api::users::Done>(reply, nullptr));
        case hotel_users_Request_disconnect_tag:
            return disconnect(h, ::hotel::api::users::from_pb(request.call.disconnect), api::Answer<::hotel::api::users::Done>(reply, nullptr));
        case hotel_users_Request_list_online_tag:
            return list_online(h, ::hotel::api::users::from_pb(request.call.list_online), api::Answer<::hotel::api::users::Users>(reply, put_users));
        case hotel_users_Request_set_look_tag:
            return set_look(h, ::hotel::api::users::from_pb(request.call.set_look), api::Answer<::hotel::api::users::Done>(reply, nullptr));
        case hotel_users_Request_describe_tag:
            return describe(h, ::hotel::api::users::from_pb(request.call.describe), api::Answer<::hotel::api::users::Details>(reply, put_details));
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::users_api
