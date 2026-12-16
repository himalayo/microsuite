#include "hotel/rooms/api.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/hotel.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/hand_items.hpp"
#include "hotel/rooms/rights.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/users/composers.hpp"
#include "platform/platform.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel::rooms_api {

namespace msg = api::rooms;

namespace {

constexpr int32_t MAX_USERS_MAX = 9998;  // Arcturus's :setmax allows 1 to 9998

int64_t now_s() { return core::now_us() / core::US_PER_S; }

// The user's unit, in the room they are in.
std::pair<Room*, RoomUnit*> unit_of(Hotel& h, int32_t user_id) {
    User* u = h.users.find_by_id(user_id);
    Room* room = u ? u->room : nullptr;
    RoomUnit* unit = room ? room->unit_of(*u) : nullptr;
    return {unit ? room : nullptr, unit};
}

msg::Unit unit_message(Room& room, RoomUnit& unit) {
    const bool sits = unit.sitting || unit.furni_sit.has_value();
    return {.room_id = room.id, .unit_id = unit.id, .x = unit.x, .y = unit.y, .z = unit.z, .head_rotation = unit.head_rotation,
            .body_rotation = unit.body_rotation, .sitting = sits, .sit_height = unit.furni_sit.value_or(sits ? 0.5 : 0),
            .riding = unit.riding_pet != 0, .can_force_posture = can_force_posture(room, unit), .user_id = unit.user ? unit.user->id : 0,
            .effect = unit.effect, .can_walk = unit.can_walk, .fast_walk = unit.fast_walk, .teleport = unit.teleport,
            .invisible = unit.invisible};
}

// The request's unit, given to what is done to it, then OK; NOT_FOUND when there is none.
template <typename F>
void with_unit(Hotel& h, const api::Answer<msg::Done>& answer, int32_t user_id, F f) {
    const auto [room, unit] = unit_of(h, user_id);
    if (!unit) return answer.status(api::Status::NOT_FOUND);
    f(*room, *unit);
    answer({});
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

}  // namespace

// ---- rooms ----

void get_room(Hotel& h, const msg::GetRoom& r, api::Answer<msg::Room> answer) {
    const Room* room = h.rooms.find(r.room_id);
    if (!room) return answer.status(api::Status::NOT_FOUND);
    answer({.id = room->id, .owner_id = room->owner_id, .loaded = room->active, .group_id = room->group ? room->group->id : 0,
            .user_count = int32_t(room->user_count()), .move_diagonally = room->move_diagonally, .hide_wired = room->hide_wired,
            .roller_speed = room->roller_speed, .allow_bots_walk = room->allow_bots_walk, .name = room->name,
            .users_max = room->users_max, .muted = room->muted, .door_x = room->model_data ? room->model_data->door_x() : 0,
            .door_y = room->model_data ? room->model_data->door_y() : 0});
}

void set_room(Hotel& h, const msg::SetRoom& r, api::Answer<msg::Done> answer) {
    Room* room = h.rooms.find(r.room_id);
    if (!room) return answer.status(api::Status::NOT_FOUND);
    if (r.users_max && (*r.users_max < 1 || *r.users_max > MAX_USERS_MAX)) return answer.status(api::Status::BAD_REQUEST);
    if (r.move_diagonally) room->move_diagonally = *r.move_diagonally;
    if (r.roller_speed) room->roller_speed = *r.roller_speed;
    if (r.allow_bots_walk) room->allow_bots_walk = *r.allow_bots_walk;
    if (r.users_max) room->users_max = *r.users_max;
    if (r.muted) room->muted = *r.muted;
    if (r.hide_wired && *r.hide_wired != room->hide_wired) {
        room->hide_wired = *r.hide_wired;
        h.rooms.events.publish(h, RoomWiredHidden{*room, room->hide_wired});
    }
    if (r.move_diagonally || r.roller_speed || r.hide_wired || r.users_max) h.rooms.changed(*room);
    answer({});
}

void get_rights(Hotel& h, const msg::GetRights& r, api::Answer<msg::Rights> answer) {
    Room* room = h.rooms.find(r.room_id);
    User* u = h.users.find_by_id(r.user_id);
    if (!room || !u) return answer.status(api::Status::NOT_FOUND);
    // What the room's group gives them: its listeners' answer, from none (in a room with no group, none).
    int32_t group_rights = RIGHTS_NONE;
    if (room->group) h.rooms.events.publish(h, RightsFiguring{*room, *u, group_rights});
    answer({.owner = is_room_owner(*room, *u), .rights = has_rights(*room, *u), .group_rights = group_rights});
}

void count_active(Hotel& h, const msg::CountActive&, api::Answer<msg::Count> answer) {
    int32_t n = 0;
    for (const Room& room : h.rooms.all()) n += room.active;
    answer({.count = n});
}

void reload(Hotel& h, const msg::Reload& r, api::Answer<msg::Done> answer) {
    // Once this request is done: everyone in the room out, and forwarded back to it.
    if (!h.rooms.find(r.room_id)) return answer.status(api::Status::NOT_FOUND);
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
    answer({});
}

// ---- what is said ----

void intercept(Hotel& h, const msg::Intercept& r, api::Answer<msg::Done> answer) {
    if (r.prefix.empty()) return answer.status(api::Status::BAD_REQUEST);  // every line: no
    h.rooms_api.interceptors.push_back({answer.client(), r.prefix});
    answer({});
}

void verdict(Hotel& h, const msg::Verdict& r, api::Answer<msg::Done> answer) {
    if (give(h, answer.client(), r.line_id, r.taken)) answer({});
    else answer.status(api::Status::NOT_FOUND);
}

void whisper(Hotel& h, const msg::Whisper& r, api::Answer<msg::Done> answer) {
    User* u = h.users.find_by_id(r.user_id);
    const RoomUnit* unit = u && u->room ? u->room->unit_of(*u) : nullptr;
    if (!unit) return answer.status(api::Status::NOT_FOUND);
    send_to(*u, RoomChatComposer{packets::out::ROOM_USER_WHISPER, unit->id, r.text, 0, r.bubble.value_or(u->settings.chat_color)});
    answer({});
}

void typing(Hotel& h, const msg::Typing& r, api::Answer<msg::Done> answer) {
    with_unit(h, answer, r.user_id, [&](Room& room, RoomUnit& unit) {
        send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_TYPING, unit.id, r.typing ? 1 : 0});
    });
}

// Said to the room as the unit, as Arcturus's RoomUserTalkComposer sent to the room: no chat range, filter or wired.
void say(Hotel& h, const msg::Say& r, api::Answer<msg::Done> answer) {
    with_unit(h, answer, r.user_id, [&](Room& room, RoomUnit& unit) {
        send_room(room, RoomChatComposer{r.shout ? packets::out::ROOM_USER_SHOUT : packets::out::ROOM_USER_TALK, unit.id, r.text, 0, r.bubble});
    });
}

// ---- units ----

void get_unit(Hotel& h, const msg::GetUnit& r, api::Answer<msg::Unit> answer) {
    const auto [room, unit] = unit_of(h, r.user_id);
    if (!unit) return answer.status(api::Status::NOT_FOUND);
    answer(unit_message(*room, *unit));
}

void get_units(Hotel& h, const msg::GetUnits& r, api::Answer<msg::Units> answer) {
    Room* room = h.rooms.find(r.room_id);
    if (!room) return answer.status(api::Status::NOT_FOUND);
    msg::Units units;
    for (RoomUnit& unit : room->users()) units.units.push_back(unit_message(*room, unit));
    answer(units);
}

void refresh_status(Hotel& h, const msg::RefreshStatus& r, api::Answer<msg::Done> answer) {
    with_unit(h, answer, r.user_id, [](Room& room, RoomUnit& unit) {
        const RoomItem* top = top_item_at(room, unit.x, unit.y);
        if (top && top->definition && !top->definition->allow_sit()) {
            unit.sitting = false;
            unit.furni_sit.reset();
        }
        send_status(room, unit);
    });
}

void sit(Hotel& h, const msg::Sit& r, api::Answer<msg::Done> answer) { with_unit(h, answer, r.user_id, make_sit); }
void stand(Hotel& h, const msg::Stand& r, api::Answer<msg::Done> answer) { with_unit(h, answer, r.user_id, make_stand); }

void lie(Hotel& h, const msg::Lie& r, api::Answer<msg::Done> answer) {
    with_unit(h, answer, r.user_id, [](Room& room, RoomUnit& unit) {
        unit.laying = true;
        send_status(room, unit);
    });
}

void set_body_rotation(Hotel& h, const msg::SetBodyRotation& r, api::Answer<msg::Done> answer) {
    with_unit(h, answer, r.user_id, [&](Room&, RoomUnit& unit) { unit.body_rotation = r.rotation & 7; });
}

void give_effect(Hotel& h, const msg::GiveEffect& r, api::Answer<msg::Done> answer) {
    with_unit(h, answer, r.user_id, [&](Room& room, RoomUnit& unit) {
        hotel::give_effect(room, unit, r.effect, r.seconds.value_or(EFFECT_FOR_EVER), now_s());
    });
}

void give_hand_item(Hotel& h, const msg::GiveHandItem& r, api::Answer<msg::Done> answer) {
    with_unit(h, answer, r.user_id, [&](Room& room, RoomUnit& unit) { hotel::give_hand_item(room, unit, r.item); });
}

void dance(Hotel& h, const msg::Dance& r, api::Answer<msg::Done> answer) {
    if (r.dance < 0 || r.dance > 4) return answer.status(api::Status::BAD_REQUEST);
    with_unit(h, answer, r.user_id, [&](Room& room, RoomUnit& unit) { set_dance(room, unit, r.dance); });
}

// What changes is shown: a unit made invisible leaves everyone's view; one made visible comes back at the door, as Arcturus's
// :invisible (RoomUnitTeleport to the door, then RoomUsers and its status to the room).
void set_unit(Hotel& h, const msg::SetUnit& r, api::Answer<msg::Done> answer) {
    with_unit(h, answer, r.user_id, [&](Room& room, RoomUnit& unit) {
        if (r.can_walk) {
            unit.can_walk = *r.can_walk;
            if (!unit.can_walk) hotel::walk_to(room, unit, unit.x, unit.y);  // stopped where it is
        }
        if (r.fast_walk) unit.fast_walk = *r.fast_walk;
        if (r.teleport) unit.teleport = *r.teleport;
        if (!r.invisible || *r.invisible == unit.invisible) return;
        unit.invisible = *r.invisible;
        if (unit.invisible) return send_room(room, RoomUserRemoveComposer{unit.id});
        if (room.model_data) {
            unit.path.clear();
            unit.x = unit.goal_x = room.model_data->door_x();
            unit.y = unit.goal_y = room.model_data->door_y();
            unit.z = tile_stack_height(room, unit.x, unit.y);
        }
        const std::span<const RoomUnit> one{&unit, 1};
        send_room(room, RoomUsersComposer{one});
        send_room(room, RoomUserStatusComposer{one});
    });
}

void walk_to(Hotel& h, const msg::WalkTo& r, api::Answer<msg::Done> answer) {
    with_unit(h, answer, r.user_id, [&](Room& room, RoomUnit& unit) {
        if (room.model_data && is_tile(*room.model_data, r.x, r.y)) hotel::walk_to(room, unit, r.x, r.y);
    });
}

// ---- for the staff ----

void kick(Hotel& h, const msg::Kick& r, api::Answer<msg::Done> answer) {
    User* u = h.users.find_by_id(r.user_id);
    if (!u || !u->room) return answer.status(api::Status::NOT_FOUND);
    kick_from_room(h, *u->room, *u, !r.not_told);
    answer({});
}

// Arcturus's :summon: out of their room, into this one past its checks, and the client sent there.
void forward(Hotel& h, const msg::Forward& r, api::Answer<msg::Done> answer) {
    User* u = h.users.find_by_id(r.user_id);
    Room* room = h.rooms.find(r.room_id);
    if (!u || !u->online() || !room) return answer.status(api::Status::NOT_FOUND);
    if (u->room == room) return answer.status(api::Status::REFUSED);
    if (u->room) leave_room(h, *u, false);
    enter_room_past_checks(h, *u, *room);
    send_to(*u, RoomIdComposer{packets::out::ROOM_FORWARD, room->id});
    answer({});
}

void room_alert(Hotel& h, const msg::RoomAlert& r, api::Answer<msg::Done> answer) {
    Room* room = h.rooms.find(r.room_id);
    if (!room) return answer.status(api::Status::NOT_FOUND);
    for (RoomUnit& unit : room->users()) {
        if (r.style == msg::RoomAlert::Style::PLAIN) send_to(*unit.user, GenericAlertComposer{r.text});
        else send_to(*unit.user, CodeMessageComposer{packets::out::ISSUE_CLOSE_NOTIFICATION, CodeMessageComposer::HANDLED, r.text});
    }
    answer({});
}

// ---- tiles and furniture ----

void get_tile(Hotel& h, const msg::GetTile& r, api::Answer<msg::Tile> answer) {
    const Room* room = h.rooms.find(r.room_id);
    if (!room || !room->model_data) return answer.status(api::Status::NOT_FOUND);
    if (!on_map(*room, r.x, r.y)) return answer({});  // exists false
    answer({.exists = true, .state = msg::TileState(tile_state(*room, r.x, r.y)), .height = room->model_data->tile_height(r.x, r.y),
            .relative_height = relative_height(*room, r.x, r.y), .stack_height = tile_stack_height(*room, r.x, r.y)});
}

void get_items(Hotel& h, const msg::GetItems& r, api::Answer<msg::Items> answer) {
    const Room* room = h.rooms.find(r.room_id);
    if (!room) return answer.status(api::Status::NOT_FOUND);
    msg::Items items;
    items.items.reserve(room->items.size());
    for (const RoomItem& item : room->items)
        items.items.push_back({.id = item.id, .owner_id = item.owner_id,
                               .interaction = item.definition ? item.definition->interaction() : std::string(),
                               .wall = item.on_wall()});
    answer(items);
}

void pick_up(Hotel& h, const msg::PickUp& r, api::Answer<msg::Done> answer) {
    Room* room = h.rooms.find(r.room_id);
    if (!room || !find_item(*room, r.item_id)) return answer.status(api::Status::NOT_FOUND);
    hotel::pick_up(h, *room, r.item_id);
    answer({});
}

uint32_t hold(Hotel& h, Room& room, RoomUnit& unit, api::ClientId client, const std::string& message, int32_t emotion, int32_t bubble,
              bool shout) {
    State& s = h.rooms_api;
    const uint32_t id = s.next_line++;
    if (s.next_line == 0) s.next_line = 1;
    s.held.push_back({id, client, unit.user ? unit.user->id : 0, room.id, message, emotion, bubble, shout, platform::now_us() + HELD_US,
                      client ? HeldLine::Verdict::Waiting : HeldLine::Verdict::Said});
    return id;
}

bool give(Hotel& h, api::ClientId client, uint32_t line_id, bool taken) {
    std::vector<HeldLine>& held = h.rooms_api.held;
    const auto it = std::ranges::find_if(held, [&](const HeldLine& l) {
        return l.id == line_id && l.client == client && l.verdict == HeldLine::Verdict::Waiting;
    });
    if (it == held.end()) return false;
    it->verdict = taken ? HeldLine::Verdict::Taken : HeldLine::Verdict::Said;
    release(h, it->user_id);
    return true;
}

bool intercept(Hotel& h, Room& room, RoomUnit& unit, std::string_view said, const std::string& message, int32_t emotion, int32_t bubble,
               bool shout) {
    State& s = h.rooms_api;
    if (!unit.user) return false;
    bool taken = false;  // Arcturus's commands come first
    h.rooms.events.publish(h, CommandOffered{room, unit, said, message, emotion, bubble, shout, taken});
    if (taken) return true;
    const int32_t user_id = unit.user->id;
    const auto by = std::ranges::find_if(s.interceptors, [&](const Interceptor& i) { return said.starts_with(i.prefix); });
    const bool behind = std::ranges::find(s.held, user_id, &HeldLine::user_id) != s.held.end();
    if (by == s.interceptors.end() && !behind) return false;
    const api::ClientId client = by == s.interceptors.end() ? 0 : by->client;
    const uint32_t id = hold(h, room, unit, client, message, emotion, bubble, shout);
    if (!client) return true;  // said once those before it are
    msg::send(h.api, client, msg::Intercepted{.line_id = id, .user_id = user_id, .room_id = room.id, .unit_id = unit.id, .text = std::string(said)});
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
