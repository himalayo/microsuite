#include "hotel/rooms/api.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/groups/membership.hpp"
#include "hotel/hotel.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/hand_items.hpp"
#include "hotel/wired/wired.hpp"
#include "platform/platform.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel::rooms_api {

namespace {

hotel_api_Answer answer_of(const hotel_rooms_Answer& rooms) {
    hotel_api_Answer a = hotel_api_Answer_init_zero;
    a.which_module = hotel_api_Answer_rooms_tag;
    a.module.rooms = rooms;
    return a;
}

hotel_rooms_Answer result(pb_size_t which) {
    hotel_rooms_Answer a = hotel_rooms_Answer_init_zero;
    a.which_result = which;
    return a;
}

int64_t now_s() { return core::now_us() / core::US_PER_S; }

// The user's unit, in the room they are in.
std::pair<Room*, RoomUnit*> unit_of(Hotel& h, int32_t user_id) {
    User* u = h.users.find_by_id(user_id);
    Room* room = u ? u->room : nullptr;
    RoomUnit* unit = room ? room->unit_of(*u) : nullptr;
    return {unit ? room : nullptr, unit};
}

// ---- rooms ----

void get_room(Hotel& h, const api::Reply& reply, const hotel_rooms_GetRoom& r) {
    const Room* room = h.rooms.find(r.room_id);
    if (!room) return reply.status(hotel_api_Status_NOT_FOUND);
    hotel_rooms_Answer a = result(hotel_rooms_Answer_room_tag);
    a.result.room = {.id = room->id, .owner_id = room->owner_id, .loaded = room->active, .group_id = room->group ? room->group->id : 0,
                     .user_count = int32_t(room->user_count()), .move_diagonally = room->move_diagonally, .hide_wired = room->hide_wired,
                     .roller_speed = room->roller_speed, .allow_bots_walk = room->allow_bots_walk};
    reply(answer_of(a));
}

void set_room(Hotel& h, const api::Reply& reply, const hotel_rooms_SetRoom& r) {
    Room* room = h.rooms.find(r.room_id);
    if (!room) return reply.status(hotel_api_Status_NOT_FOUND);
    if (r.has_move_diagonally) room->move_diagonally = r.move_diagonally;
    if (r.has_roller_speed) room->roller_speed = r.roller_speed;
    if (r.has_allow_bots_walk) room->allow_bots_walk = r.allow_bots_walk;
    if (r.has_hide_wired && r.hide_wired != room->hide_wired) hide_wired(h, *room, r.hide_wired);
    if (r.has_move_diagonally || r.has_roller_speed || r.has_hide_wired) h.rooms.changed(*room);
    reply.status(hotel_api_Status_OK);
}

void get_rights(Hotel& h, const api::Reply& reply, const hotel_rooms_GetRights& r) {
    const Room* room = h.rooms.find(r.room_id);
    const User* u = h.users.find_by_id(r.user_id);
    if (!room || !u) return reply.status(hotel_api_Status_NOT_FOUND);
    hotel_rooms_Answer a = result(hotel_rooms_Answer_rights_tag);
    a.result.rights = {.owner = is_room_owner(*room, *u), .rights = has_rights(*room, *u),
                       .group_rights = room->group ? group_rights_level(*room->group, u->id) : 0};
    reply(answer_of(a));
}

void count_active(Hotel& h, const api::Reply& reply) {
    hotel_rooms_Answer a = result(hotel_rooms_Answer_count_tag);
    for (const Room& room : h.rooms.all()) a.result.count.count += room.active;
    reply(answer_of(a));
}

// ---- units ----

void get_unit(Hotel& h, const api::Reply& reply, const hotel_rooms_GetUnit& r) {
    const auto [room, unit] = unit_of(h, r.user_id);
    if (!unit) return reply.status(hotel_api_Status_NOT_FOUND);
    hotel_rooms_Answer a = result(hotel_rooms_Answer_unit_tag);
    const bool sits = unit->sitting || unit->furni_sit.has_value();
    a.result.unit = {.room_id = room->id, .unit_id = unit->id, .x = unit->x, .y = unit->y, .z = unit->z, .head_rotation = unit->head_rotation,
                     .body_rotation = unit->body_rotation, .sitting = sits, .sit_height = unit->furni_sit.value_or(sits ? 0.5 : 0),
                     .riding = unit->riding_pet != 0, .can_force_posture = can_force_posture(*room, *unit)};
    reply(answer_of(a));
}

// The request's unit, given to what is done to it; NOT_FOUND when there is none.
template <typename F>
void with_unit(Hotel& h, const api::Reply& reply, int32_t user_id, F f) {
    const auto [room, unit] = unit_of(h, user_id);
    if (!unit) return reply.status(hotel_api_Status_NOT_FOUND);
    f(*room, *unit);
    reply.status(hotel_api_Status_OK);
}

void refresh_status(Room& room, RoomUnit& unit) {
    const RoomItem* top = top_item_at(room, unit.x, unit.y);
    if (top && top->definition && !top->definition->allow_sit()) {
        unit.sitting = false;
        unit.furni_sit.reset();
    }
    send_status(room, unit);
}

// ---- tiles and furniture ----

void get_tile(Hotel& h, const api::Reply& reply, const hotel_rooms_GetTile& r) {
    const Room* room = h.rooms.find(r.room_id);
    if (!room || !room->model_data) return reply.status(hotel_api_Status_NOT_FOUND);
    hotel_rooms_Answer a = result(hotel_rooms_Answer_tile_tag);
    if (on_map(*room, r.x, r.y)) {
        a.result.tile = {.exists = true, .state = hotel_rooms_TileState(tile_state(*room, r.x, r.y)),
                         .height = room->model_data->tile_height(r.x, r.y), .relative_height = relative_height(*room, r.x, r.y),
                         .stack_height = tile_stack_height(*room, r.x, r.y)};
    }
    reply(answer_of(a));
}

void get_items(Hotel& h, const api::Reply& reply, const hotel_rooms_GetItems& r) {
    const Room* room = h.rooms.find(r.room_id);
    if (!room) return reply.status(hotel_api_Status_NOT_FOUND);
    std::vector<hotel_rooms_Item> items;
    items.reserve(room->items.size());
    for (const RoomItem& item : room->items)
        items.push_back({.id = item.id, .owner_id = item.owner_id,
                         .interaction = const_cast<char*>(item.definition ? item.definition->interaction().c_str() : ""),
                         .wall = item.on_wall()});
    hotel_rooms_Answer a = result(hotel_rooms_Answer_items_tag);
    a.result.items = {.items_count = pb_size_t(items.size()), .items = items.data()};
    reply(answer_of(a));
}

void pick_up_item(Hotel& h, const api::Reply& reply, const hotel_rooms_PickUp& r) {
    Room* room = h.rooms.find(r.room_id);
    if (!room || !find_item(*room, r.item_id)) return reply.status(hotel_api_Status_NOT_FOUND);
    pick_up(h, *room, r.item_id);
    reply.status(hotel_api_Status_OK);
}

// Once this request is done: everyone in the room out, and forwarded back to it.
void reload(Hotel& h, const api::Reply& reply, const hotel_rooms_Reload& r) {
    if (!h.rooms.find(r.room_id)) return reply.status(hotel_api_Status_NOT_FOUND);
    const int32_t room_id = r.room_id;
    Hotel* hotel = &h;
    platform::post([hotel, room_id] {
        Room* room = hotel->rooms.find(room_id);
        if (!room) return;
        std::vector<int32_t> were;
        for (RoomUnit& unit : room->users()) were.push_back(unit.user->id);
        eject_all(*hotel, *room);
        for (const int32_t id : were)
            if (User* u = hotel->users.find_by_id(id)) send_to(*u, RoomIdComposer{packets::out::ROOM_FORWARD, room_id});
    });
    reply.status(hotel_api_Status_OK);
}

void intercept_lines(Hotel& h, const api::Reply& reply, const hotel_rooms_Intercept& r) {
    const std::string_view prefix = r.prefix ? r.prefix : "";
    if (prefix.empty()) return reply.status(hotel_api_Status_BAD_REQUEST);  // every line: no
    h.rooms_api.interceptors.push_back({reply.client(), std::string(prefix)});
    reply.status(hotel_api_Status_OK);
}

// The user's held lines, from their first, while each has its verdict: said (if they are still in its room), or not.
void release(Hotel& h, int32_t user_id) {
    for (;;) {
        std::vector<HeldLine>& held = h.rooms_api.held;
        const auto it = std::ranges::find(held, user_id, &HeldLine::user_id);
        if (it == held.end() || it->verdict == HeldLine::Verdict::Waiting) return;
        HeldLine line = std::move(*it);
        held.erase(it);  // before it is said: saying it may hold another
        if (line.verdict == HeldLine::Verdict::Taken) continue;
        User* u = h.users.find_by_id(line.user_id);
        Room* room = u ? u->room : nullptr;
        RoomUnit* unit = room && room->id == line.room_id ? room->unit_of(*u) : nullptr;
        if (unit) say_aloud(h, *room, *unit, std::move(line.message), line.emotion, line.bubble, line.shout);
    }
}

// The line's verdict: taken, it is never said; given back, it is said, once the user's lines before it are.
void give_verdict(Hotel& h, const api::Reply& reply, const hotel_rooms_Verdict& r) {
    std::vector<HeldLine>& held = h.rooms_api.held;
    const auto it = std::ranges::find_if(held, [&](const HeldLine& l) {
        return l.id == r.line_id && l.client == reply.client() && l.verdict == HeldLine::Verdict::Waiting;
    });
    if (it == held.end()) return reply.status(hotel_api_Status_NOT_FOUND);  // too late: given back already
    it->verdict = r.taken ? HeldLine::Verdict::Taken : HeldLine::Verdict::Said;
    const int32_t user_id = it->user_id;
    reply.status(hotel_api_Status_OK);
    release(h, user_id);
}

void whisper(Hotel& h, const api::Reply& reply, const hotel_rooms_Whisper& r) {
    User* u = h.users.find_by_id(r.user_id);
    const RoomUnit* unit = u && u->room ? u->room->unit_of(*u) : nullptr;
    if (!unit) return reply.status(hotel_api_Status_NOT_FOUND);
    const int32_t bubble = r.has_bubble ? r.bubble : u->settings.chat_color;
    send_to(*u, RoomChatComposer{packets::out::ROOM_USER_WHISPER, unit->id, r.text ? r.text : "", 0, bubble});
    reply.status(hotel_api_Status_OK);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_rooms_Request& request) {
    const auto& c = request.call;
    switch (request.which_call) {
        case hotel_rooms_Request_get_room_tag: return get_room(h, reply, c.get_room);
        case hotel_rooms_Request_set_room_tag: return set_room(h, reply, c.set_room);
        case hotel_rooms_Request_get_rights_tag: return get_rights(h, reply, c.get_rights);
        case hotel_rooms_Request_get_unit_tag: return get_unit(h, reply, c.get_unit);
        case hotel_rooms_Request_get_tile_tag: return get_tile(h, reply, c.get_tile);
        case hotel_rooms_Request_get_items_tag: return get_items(h, reply, c.get_items);
        case hotel_rooms_Request_count_active_tag: return count_active(h, reply);
        case hotel_rooms_Request_intercept_tag: return intercept_lines(h, reply, c.intercept);
        case hotel_rooms_Request_verdict_tag: return give_verdict(h, reply, c.verdict);
        case hotel_rooms_Request_whisper_tag: return whisper(h, reply, c.whisper);
        case hotel_rooms_Request_typing_tag:
            return with_unit(h, reply, c.typing.user_id, [&](Room& room, RoomUnit& unit) {
                send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_TYPING, unit.id, c.typing.typing ? 1 : 0});
            });
        case hotel_rooms_Request_refresh_status_tag: return with_unit(h, reply, c.refresh_status.user_id, refresh_status);
        case hotel_rooms_Request_sit_tag: return with_unit(h, reply, c.sit.user_id, make_sit);
        case hotel_rooms_Request_stand_tag: return with_unit(h, reply, c.stand.user_id, make_stand);
        case hotel_rooms_Request_lie_tag:
            return with_unit(h, reply, c.lie.user_id, [](Room& room, RoomUnit& unit) {
                unit.laying = true;
                send_status(room, unit);
            });
        case hotel_rooms_Request_set_body_rotation_tag:
            return with_unit(h, reply, c.set_body_rotation.user_id,
                             [&](Room&, RoomUnit& unit) { unit.body_rotation = c.set_body_rotation.rotation & 7; });
        case hotel_rooms_Request_give_effect_tag:
            return with_unit(h, reply, c.give_effect.user_id, [&](Room& room, RoomUnit& unit) {
                give_effect(room, unit, c.give_effect.effect, c.give_effect.has_seconds ? c.give_effect.seconds : EFFECT_FOR_EVER, now_s());
            });
        case hotel_rooms_Request_give_hand_item_tag:
            return with_unit(h, reply, c.give_hand_item.user_id,
                             [&](Room& room, RoomUnit& unit) { give_hand_item(room, unit, c.give_hand_item.item); });
        case hotel_rooms_Request_pick_up_tag: return pick_up_item(h, reply, c.pick_up);
        case hotel_rooms_Request_reload_tag: return reload(h, reply, c.reload);
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

bool intercept(Hotel& h, Room& room, RoomUnit& unit, std::string_view said, const std::string& message, int32_t emotion, int32_t bubble,
               bool shout) {
    State& s = h.rooms_api;
    if (!unit.user) return false;
    const int32_t user_id = unit.user->id;
    const auto by = std::ranges::find_if(s.interceptors, [&](const Interceptor& i) { return said.starts_with(i.prefix); });
    const bool behind = std::ranges::find(s.held, user_id, &HeldLine::user_id) != s.held.end();
    if (by == s.interceptors.end() && !behind) return false;
    const uint32_t id = s.next_line++;
    if (s.next_line == 0) s.next_line = 1;
    const api::ClientId client = by == s.interceptors.end() ? 0 : by->client;
    s.held.push_back({id, client, user_id, room.id, message, emotion, bubble, shout, platform::now_us() + HELD_US,
                      client ? HeldLine::Verdict::Waiting : HeldLine::Verdict::Said});
    if (!client) return true;  // said once those before it are
    const std::string text(said);
    hotel_api_Event e = hotel_api_Event_init_zero;
    e.which_module = hotel_api_Event_rooms_tag;
    e.module.rooms.which_event = hotel_rooms_Event_intercepted_tag;
    e.module.rooms.event.intercepted = {.line_id = id, .user_id = user_id, .room_id = room.id, .unit_id = unit.id,
                                        .text = const_cast<char*>(text.c_str())};
    h.api.send(client, e);
    return true;
}

namespace {

// Every line of these users that has its verdict, said in order.
void release_all(Hotel& h, std::vector<int32_t> users) {
    std::ranges::sort(users);
    const auto [first, last] = std::ranges::unique(users);
    users.erase(first, last);
    for (const int32_t user_id : users) release(h, user_id);
}

}  // namespace

void listen(Hotel& h) {
    // A client gone: what it intercepted is no longer, and the lines it held are said (as if given back).
    h.api.on_disconnect([&h](api::ClientId id) {
        State& s = h.rooms_api;
        std::erase_if(s.interceptors, [id](const Interceptor& i) { return i.client == id; });
        std::vector<int32_t> users;
        for (HeldLine& line : s.held) {
            if (line.client != id || line.verdict != HeldLine::Verdict::Waiting) continue;
            line.verdict = HeldLine::Verdict::Said;
            users.push_back(line.user_id);
        }
        release_all(h, std::move(users));
    });
    // A client that has not answered in time: given back for it.
    h.events.listen<Housekeeping>([](Hotel& h, const Housekeeping&) {
        const int64_t now = platform::now_us();
        std::vector<int32_t> users;
        for (HeldLine& line : h.rooms_api.held) {
            if (line.verdict != HeldLine::Verdict::Waiting || now < line.deadline_us) continue;
            line.verdict = HeldLine::Verdict::Said;
            users.push_back(line.user_id);
        }
        release_all(h, std::move(users));
    });
}

}  // namespace hotel::rooms_api
