#include "hotel/moderation/record.hpp"

#include <cstdint>

#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/support.hpp"
#include "hotel/moderation/tickets.hpp"
#include "hotel/common/record.hpp"
#include "hotel/moderation/user.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using namespace record;

// A time that is 0 for none: saved as 0, and read back as 0.
void add_optional_time(cJSON* o, const char* name, int64_t s) {
    if (s == 0) add(o, name, int64_t(0));
    else add_time(o, name, s);
}
int64_t optional_time_s(const cJSON* o, const char* name) { return number(o, name, 0) == 0 ? 0 : time_s(o, name, 0); }

TicketType ticket_type(int32_t v, TicketType fallback) {
    switch (TicketType(v)) {
        case TicketType::Normal:
        case TicketType::Automatic:
        case TicketType::GuideSystem:
        case TicketType::Im:
        case TicketType::Room:
        case TicketType::Guardian:
        case TicketType::Discussion:
        case TicketType::Photo: return TicketType(v);
    }
    return fallback;
}

void save_user(Hotel&, const UserSaving& e) {
    const UserModeration& m = moderation_of(e.user);
    cJSON* o = cJSON_CreateObject();
    add_objects(o, "sanctions", m.sanctions, [](cJSON* s, const Sanction& x) {
        add(s, "level", x.level);
        add_optional_time(s, "probation_until", x.probation_until_s);
        add(s, "reason", x.reason);
        add_optional_time(s, "trade_locked_until", x.trade_locked_until_s);
        add_bool(s, "muted", x.muted);
        add_optional_time(s, "mute_until", x.mute_until_s);
    });
    add_optional_time(o, "banned_until", m.banned_until_s);
    add(o, "ban_reason", m.ban_reason);
    add(o, "bans", m.bans);
    add(o, "calls_for_help", m.calls_for_help);
    cJSON_AddItemToObject(e.record, "moderation", o);
}

void load_user(Hotel&, const UserLoading& e) {
    const cJSON* o = item(e.record, "moderation");
    if (!cJSON_IsObject(o)) return;
    UserModeration& m = moderation_of(e.user);
    m.sanctions.clear();
    each_object(o, "sanctions", [&m](const cJSON* s) {
        Sanction x;
        x.level = int32(s, "level", 1);
        if (x.level < 1 || x.level > moderation::TOP_SANCTION_LEVEL) return;
        x.probation_until_s = optional_time_s(s, "probation_until");
        x.reason = string(s, "reason");
        x.trade_locked_until_s = optional_time_s(s, "trade_locked_until");
        x.muted = boolean(s, "muted", false);
        x.mute_until_s = optional_time_s(s, "mute_until");
        m.sanctions.push_back(std::move(x));
    });
    m.banned_until_s = optional_time_s(o, "banned_until");
    m.ban_reason = string(o, "ban_reason");
    m.bans = int32(o, "bans", 0);
    m.calls_for_help = int32(o, "calls_for_help", 0);
}

}  // namespace

void ticket_to_record(const Ticket& t, cJSON* o) {
    add(o, "state", int32_t(t.state));
    add(o, "type", int32_t(t.type));
    add(o, "category", t.category);
    add_time(o, "created", t.created_s);
    add(o, "sender", t.sender_id);
    add(o, "sender_name", t.sender_name);
    add(o, "reported", t.reported_id);
    add(o, "reported_name", t.reported_name);
    add(o, "room", t.room_id);
    add(o, "group", t.group_id);
    add(o, "thread", t.thread_id);
    add(o, "post", t.post_id);
    add(o, "mod", t.mod_id);
    add(o, "mod_name", t.mod_name);
    add(o, "message", t.message);
    add_objects(o, "chat", t.chat, [](cJSON* e, const TicketLine& l) {
        add(e, "user", l.user_id);
        add(e, "username", l.username);
        add(e, "message", l.message);
    });
}

void ticket_from_record(const Hotel& h, const cJSON* o, Ticket& t) {
    t.type = ticket_type(int32(o, "type", int32_t(t.type)), t.type);
    t.category = int32(o, "category", t.category);
    t.created_s = time_s(o, "created", t.created_s);
    t.sender_id = int32(o, "sender", 0);
    t.sender_name = string(o, "sender_name");
    t.reported_id = int32(o, "reported", 0);
    t.reported_name = string(o, "reported_name");
    t.room_id = int32(o, "room", 0);
    t.group_id = int32(o, "group", -1);
    t.thread_id = int32(o, "thread", -1);
    t.post_id = int32(o, "post", -1);
    t.mod_id = int32(o, "mod", -1);
    t.mod_name = string(o, "mod_name");
    t.message = string(o, "message");
    each_object(o, "chat", [&t](const cJSON* e) {
        t.chat.push_back({int32(e, "user", 0), string(e, "username"), string(e, "message")});
    });
    t.state = int32(o, "state", 1) == int32_t(TicketState::Picked) ? TicketState::Picked : TicketState::Open;
    if (t.state == TicketState::Picked && !h.users.find_by_id(t.mod_id)) {
        t.state = TicketState::Open;
        t.mod_id = 0;
        t.mod_name.clear();
    }
}

void listen_user_moderation_records(Hotel& h) {
    h.events.listen<UserSaving>(save_user);
    h.events.listen<UserLoading>(load_user);
}

}  // namespace hotel
