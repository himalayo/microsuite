#include "hotel/rooms/entry.hpp"

#include <string>

#include "core/redis.hpp"
#include "hotel/common/text.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

void send_to(User& u, const Composer& p) {
    if (Connection* c = connection_of(u)) send(*c, p);
}

InRoom in_room(Connection& c) {
    if (!c.authed || !c.user->room) return {};
    RoomUnit* unit = c.user->room->unit_of(*c.user);
    return unit ? InRoom{c.user->room, unit} : InRoom{};
}

bool has_rights(const Room& room, const User& u) { return is_room_owner(room, u); }

void send_room(Room& room, const Composer& p) {
    for (RoomUnit& unit : room.units)
        if (Connection* c = connection_of(*unit.user)) send(*c, p);
}

namespace {
const char* TAG = "rooms";

constexpr int32_t RIGHTS_NONE = 0;
constexpr int32_t RIGHTS_MODERATOR = 5;  // Arcturus's RoomRightLevels.MODERATOR, which owners get


// Drops the room's model when nobody is in it or entering it, as Arcturus unloads an empty room; unit ids start again from 0.
void release_model_if_unused(const UserStore& users, Room& room) {
    if (!room.units.empty()) return;
    for (const User& u : users)
        if (u.id > 0 && u.loading_room == room.id) return;
    room.model_data.reset();
    room.next_unit_id = 0;
}

void stop_loading(Hotel& h, User& u) {
    const int32_t id = std::exchange(u.loading_room, 0);
    if (Room* room = id ? h.rooms.find(id) : nullptr) release_model_if_unused(h.users, *room);
}

void to_hotel_view(Hotel& h, User& u) {
    stop_loading(h, u);
    send_to(u, Composer{packets::out::HOTEL_VIEW});
}

// Arcturus's refreshRightsForHabbo: RoomOwner for owners, then their level, and the rights list for owners.
int32_t send_rights(User& u, const Room& room) {
    const bool owner = is_room_owner(room, u);
    if (owner) send_to(u, Composer{packets::out::ROOM_OWNER});
    const int32_t level = owner ? RIGHTS_MODERATOR : RIGHTS_NONE;
    send_to(u, RoomRightsComposer{level});
    if (level == RIGHTS_MODERATOR) send_to(u, RoomRightsListComposer{room.id});
    return level;
}

// The rest of Arcturus's openRoom, once the room has its model.
void send_room_open(Hotel& h, User& u, Room& room) {
    send_to(u, Composer{packets::out::ROOM_OPEN});
    send_to(u, RoomReadyComposer{room.model_data->name(), room.id});
    if (room.paper_wall != "0.0") send_to(u, RoomPaintComposer{"wallpaper", room.paper_wall});
    if (room.paper_floor != "0.0") send_to(u, RoomPaintComposer{"floor", room.paper_floor});
    send_to(u, RoomPaintComposer{"landscape", room.paper_landscape});
    send_rights(u, room);
    send_to(u, RoomScoreComposer{room.score, room.owner_id != u.id});  // no votes yet: anyone but the owner may vote
    send_to(u, RoomEventComposer{});
    if (room.owner_id != u.id && std::ranges::find(u.visited_rooms, room.id) == u.visited_rooms.end()) {
        u.visited_rooms.push_back(room.id);
        progress_achievement_named(h, u, "RoomEntry", 1);
    }
}

// Arcturus's openRoom: past the access checks.
void open_room(Hotel& h, User& u, Room& room) {
    send_to(u, HideDoorbellComposer{});
    if (room.user_count() >= room.users_max && u.rank().full_rooms != Access::Yes && !is_room_owner(room, u))
        return send_to(u, RoomEnterErrorComposer{RoomEnterErrorComposer::FULL});
    u.loading_room = room.id;
    if (!room.model_data) room.model_data = cached_room_model(room.model);
    if (room.model_data) return send_room_open(h, u, room);

    // The room may have gone by the time Redis answers, so it is looked up again, and the user may have given up on it.
    const int32_t room_id = room.id;
    const std::string model = room.model;
    auto loaded = [room_id, model](Hotel& h, User& u, core::redis::Result& res) {
        if (u.loading_room != room_id) return;
        Room* r = h.rooms.find(room_id);
        if (!r) return to_hotel_view(h, u);
        if (!r->model_data) {
            if (!res.ok) {
                LOGW(TAG, "Redis unavailable: user %ld cannot enter room %ld", long(u.id), long(room_id));
                return to_hotel_view(h, u);
            }
            std::shared_ptr<const RoomModel> m;
            if (res.replies[0].is_bulk()) m = RoomModel::parse(model, res.replies[0].str);
            if (!m) {
                LOGW(TAG, "room %ld: model \"%s\" missing or malformed in Redis", long(room_id), model.c_str());
                return to_hotel_view(h, u);
            }
            cache_room_model(m);
            r->model_data = std::move(m);
        }
        send_room_open(h, u, *r);
    };
    if (!query_for(h, u, {{"HGET", "room_models", model}}, loaded)) {
        LOGW(TAG, "Redis queue full: user %ld cannot enter room %ld", long(u.id), long(room_id));
        to_hotel_view(h, u);
    }
}

// Arcturus's enterRoom(habbo, room): the second step.
void enter_room(User& u, Room& room) {
    const RoomModel& m = *room.model_data;
    u.loading_room = 0;
    const int32_t level = send_rights(u, room);
    RoomUnit unit;
    unit.id = room.next_unit_id++;
    unit.user = &u;
    unit.x = unit.prev_x = unit.goal_x = m.door_x();
    unit.y = unit.prev_y = unit.goal_y = m.door_y();
    unit.z = unit.prev_z = m.door_z();
    unit.head_rotation = unit.body_rotation = m.door_direction();
    unit.rights_level = level;
    room.units.push_back(unit);
    u.room = &room;
    u.set_in_room(true);

    // Everyone, the newcomer included (as Arcturus, whose list already holds them), sees the newcomer; then the newcomer gets
    // everyone.
    const std::span<const RoomUnit> one{&room.units.back(), 1};
    send_room(room, RoomUsersComposer{one});
    send_room(room, RoomUserStatusComposer{one});
    send_to(u, RoomUsersComposer{room.units});
    send_to(u, RoomUserStatusComposer{room.units});
    send_room(room, RoomUserEffectComposer{unit.id, 0});  // the activated effect: none can be activated yet
    send_to(u, RoomUsersComposer{{}});                    // bots
    send_to(u, RoomPaneComposer{room.id, is_room_owner(room, u)});
    send_to(u, RoomThicknessComposer{room});
    send_to(u, RoomDataComposer{room, u, false, true});
    send_to(u, RoomWallItemsComposer{});
    send_to(u, RoomFloorItemsComposer{});
    send_to(u, RoomUsersGuildBadgesComposer{});
}

}  // namespace

bool is_room_owner(const Room& room, const User& user) {
    return room.owner_id == user.id || user.rank().any_room_owner == Access::Yes;
}

void leave_room(Hotel& h, User& u, bool hotel_view) {
    stop_loading(h, u);
    if (Room* room = std::exchange(u.room, nullptr)) {
        if (const RoomUnit* unit = room->unit_of(u)) {
            const int32_t id = unit->id;
            std::erase_if(room->units, [&u](const RoomUnit& x) { return x.user == &u; });
            send_room(*room, RoomUserRemoveComposer{id});
        }
        u.set_in_room(false);
        release_model_if_unused(h.users, *room);
    }
    if (hotel_view) send_to(u, Composer{packets::out::HOTEL_VIEW});
}

void rooms_on_user_removing(Hotel& h, const UserRemoving& e) { leave_room(h, e.user, false); }

void eject_all(Hotel& h, Room& room) {
    while (!room.units.empty()) leave_room(h, *room.units.back().user, true);
    for (User& u : h.users)
        if (u.id > 0 && u.loading_room == room.id) to_hotel_view(h, u);
}

bool on_get_guest_room(Hotel& h, Connection& c, Reader& r) {
    if (!c.authed) return true;
    const int32_t id = r.i32();
    const int32_t a = r.i32();
    const int32_t b = r.i32();
    if (!r.ok()) return false;
    if (const Room* room = h.rooms.find(id)) send(c, RoomDataComposer{*room, *c.user, true, !(a == 0 && b == 1)});
    return true;
}

bool on_room_enter(Hotel& h, Connection& c, Reader& r) {
    if (!c.authed) return true;
    const int32_t id = r.i32();
    const std::string_view password = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    // As Arcturus: ignored while another room is loading. (Its one-a-second limit compares seconds with milliseconds, so it never
    // applies, and is left out.)
    if (u.loading_room != 0) return true;
    if (u.room) leave_room(h, u, false);
    Room* room = h.rooms.find(id);
    if (!room) return true;
    if (is_room_owner(*room, u) || room->state == RoomState::Open || u.rank().enter_any_room == Access::Yes) {
        open_room(h, u, *room);
    } else if (room->state == RoomState::Locked) {
        // Arcturus rings the doorbell for anyone in the room with rights; nobody has rights but the owner, and the doorbell is not
        // here yet, so it is as when nobody with rights is in.
        send(c, RoomAccessDeniedComposer{});
        to_hotel_view(h, u);
    } else if (room->state == RoomState::Password) {
        if (text::iequals(room->password, password)) {
            open_room(h, u, *room);
        } else {
            send(c, GenericErrorComposer{GenericErrorComposer::WRONG_PASSWORD});
            to_hotel_view(h, u);
        }
    } else {  // invisible
        to_hotel_view(h, u);
    }
    return true;
}

bool on_room_entry_data(Hotel& h, Connection& c) {
    if (!c.authed) return true;
    User& u = *c.user;
    if (u.loading_room == 0) return true;
    Room* room = h.rooms.find(u.loading_room);
    if (!room || !room->model_data) return true;  // asked before RoomReady: the model is still on its way
    send(c, RoomRelativeMapComposer{*room->model_data});
    send(c, RoomHeightMapComposer{*room->model_data, room->wall_height});
    enter_room(u, *room);
    return true;
}

bool on_hotel_view(Hotel& h, Connection& c) {
    if (!c.authed) return true;
    // Arcturus's HotelViewEvent: out of the room, with HotelView, as leaveRoom sends it.
    User& u = *c.user;
    stop_loading(h, u);
    if (u.room) leave_room(h, u, true);
    return true;
}

}  // namespace hotel
