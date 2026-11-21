#include "hotel/rooms/expressions.hpp"

#include <cstdlib>

#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

constexpr int32_t ACTION_IDLE = 5;
constexpr int32_t ACTION_LAST = 7;  // Arcturus's RoomUserAction: an unknown action is NONE, 0

// Arcturus's Room.dance: told only when it changes.
void set_dance(Room& room, RoomUnit& unit, int32_t dance) {
    if (unit.dance == dance) return;
    unit.dance = dance;
    send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_DANCE, unit.id, dance});
}

// One unit's status, to the room, now.
void send_status(Room& room, RoomUnit& unit) {
    const uint16_t index[] = {uint16_t(&unit - room.units.data())};
    send_room(room, RoomUserStatusComposer{room.units, index});
}

}  // namespace

bool is_idle(const RoomUnit& unit) { return unit.idle_ticks > IDLE_TICKS; }

void un_idle(Room& room, RoomUnit& unit) {
    unit.idle_ticks = 0;
    send_room(room, RoomUnitIdleComposer{unit.id, false});
}

bool tick_idle(Room& room, RoomUnit& unit) {
    if (!is_idle(unit)) {
        unit.idle_ticks++;
        if (is_idle(unit) && unit.dance == 0) send_room(room, RoomUnitIdleComposer{unit.id, true});
        return false;
    }
    unit.idle_ticks++;
    return unit.idle_ticks >= IDLE_KICK_TICKS && !is_room_owner(room, *unit.user);
}

bool on_dance(Connection& c, Reader& r) {
    const int32_t dance = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit || dance < 0 || dance > 5) return true;
    unit->dance = dance;
    un_idle(*room, *unit);
    send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_DANCE, unit->id, dance});
    return true;
}

bool on_action(Connection& c, Reader& r) {
    int32_t action = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit) return true;
    if (action < 0 || action > ACTION_LAST) action = 0;
    if (action == ACTION_IDLE) {  // Arcturus's Room.idle
        unit->idle_ticks = IDLE_TICKS + 1;
        set_dance(*room, *unit, 0);
        send_room(*room, RoomUnitIdleComposer{unit->id, true});
    } else {
        un_idle(*room, *unit);
    }
    send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_ACTION, unit->id, action});
    return true;
}

bool on_sign(Connection& c, Reader& r) {
    const int32_t sign = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit) return true;
    unit->sign = sign;  // shown on the next tick
    un_idle(*room, *unit);
    return true;
}

bool on_sit(Connection& c) {
    const auto [room, unit] = in_room(c);
    if (!unit) return true;
    if (!unit->path.empty() || unit->moving) {  // Arcturus's stopWalking
        unit->path.clear();
        unit->moving = false;
        unit->goal_x = unit->x;
        unit->goal_y = unit->y;
    }
    if (!unit->sitting) {  // Arcturus's makeSit: on a straight rotation
        set_dance(*room, *unit, 0);
        unit->sitting = true;
        unit->body_rotation -= unit->body_rotation % 2;
        send_status(*room, *unit);
    }
    un_idle(*room, *unit);
    return true;
}

bool on_look_at(Connection& c, Reader& r) {
    const int32_t x = r.i32();
    const int32_t y = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit || !room->model_data || !unit->path.empty() || unit->moving || is_idle(*unit)) return true;
    const RoomModel& m = *room->model_data;
    if ((x == unit->x && y == unit->y) || x < 0 || y < 0 || x >= m.width() || y >= m.height()) return true;
    // Arcturus's lookAtPoint: the body turns too when standing; the head only as far as one step from the body.
    const int32_t rotation = rotation_towards(unit->x, unit->y, x, y);
    if (!unit->sitting) unit->body_rotation = rotation;
    if (std::abs(rotation - unit->body_rotation) <= 1) unit->head_rotation = rotation;
    unit->status_changed = true;  // sent on the next tick
    return true;
}

}  // namespace hotel
