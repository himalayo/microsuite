#include "hotel/rooms/expressions.hpp"

#include <cstdlib>

#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

constexpr int32_t ACTION_IDLE = 5;
constexpr int32_t ACTION_THUMB_UP = 7;
constexpr int32_t ACTION_LAST = 7;  // Arcturus's RoomUserAction: an unknown action is NONE, 0

}  // namespace

void set_dance(Room& room, RoomUnit& unit, int32_t dance) {
    if (unit.dance == dance) return;
    unit.dance = dance;
    send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_DANCE, unit.id, dance});
}

void send_status(Room& room, RoomUnit& unit) {
    const uint16_t index[] = {uint16_t(&unit - room.units.data())};
    send_room(room, RoomUserStatusComposer{room.units, index});
    status_sent(unit);
}

bool can_force_posture(const Room& room, const RoomUnit& unit) {
    const RoomItem* top = top_item_at(room, unit.x, unit.y);
    if (!top || !top->definition) return true;
    const std::string_view type = top->definition->interaction();
    return type != "water" && type != "water_item";
}

void make_sit(Room& room, RoomUnit& unit) {
    if (unit.sitting || unit.furni_sit || !can_force_posture(room, unit)) return;
    set_dance(room, unit, 0);
    unit.sitting = true;
    unit.body_rotation -= unit.body_rotation % 2;
    send_status(room, unit);
}

void make_stand(Room& room, RoomUnit& unit) {
    const RoomItem* top = top_item_at(room, unit.x, unit.y);
    if (top && top->definition && top->definition->allow_sit() && top->definition->allow_lay()) return;
    unit.body_rotation -= unit.body_rotation % 2;
    unit.sitting = false;
    unit.furni_sit.reset();
    send_status(room, unit);
}

bool is_idle(const RoomUnit& unit) { return unit.idle_ticks > IDLE_TICKS; }

void give_effect(Room& room, RoomUnit& unit, int32_t effect, int64_t seconds, int64_t now_s) {
    unit.effect = effect;
    unit.effect_until_s = seconds >= EFFECT_FOR_EVER - now_s ? EFFECT_FOR_EVER : now_s + seconds;
    send_room(room, RoomUserEffectComposer{unit.id, effect});
}

void tick_effect(Room& room, RoomUnit& unit, int64_t now_s) {
    if (unit.effect > 0 && now_s > unit.effect_until_s) give_effect(room, unit, 0, EFFECT_FOR_EVER, now_s);
}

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

bool on_dance(Hotel&, Connection& c, Reader& r) {
    const int32_t dance = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit || dance < 0 || dance > 5) return true;
    unit->dance = dance;
    un_idle(*room, *unit);
    send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_DANCE, unit->id, dance});
    return true;
}

bool on_action(Hotel&, Connection& c, Reader& r) {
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

bool on_respect(Hotel& h, Connection& c, Reader& r) {
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit) return true;
    User& by = *c.user;
    if (user_id == int32_t(by.id) || by.respect_points_to_give() == 0) return true;
    User* target = nullptr;
    for (const RoomUnit& u : room->units)
        if (u.user && int32_t(u.user->id) == user_id) target = u.user;
    if (!target) return true;
    target->set_respect_points_received(target->respect_points_received() + 1);
    by.set_respect_points_given(by.respect_points_given() + 1);
    by.set_respect_points_to_give(by.respect_points_to_give() - 1);
    send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_RESPECT, user_id, int32_t(target->respect_points_received())});
    send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_ACTION, unit->id, ACTION_THUMB_UP});
    h.events.publish(h, RespectGiven{by, *target});
    un_idle(*room, *unit);
    set_dance(*room, *unit, 0);
    return true;
}

bool on_sign(Hotel&, Connection& c, Reader& r) {
    const int32_t sign = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit) return true;
    unit->sign = sign;  // shown on the next tick
    un_idle(*room, *unit);
    return true;
}

bool on_sit(Hotel&, Connection& c, Reader&) {
    const auto [room, unit] = in_room(c);
    if (!unit) return true;
    if (has_way(*unit) || unit->moving) {  // Arcturus's stopWalking
        unit->path.clear();
        unit->wanted.reset();
        unit->moving = false;
        unit->goal_x = unit->x;
        unit->goal_y = unit->y;
    }
    make_sit(*room, *unit);
    un_idle(*room, *unit);
    return true;
}

bool on_look_at(Hotel&, Connection& c, Reader& r) {
    const int32_t x = r.i32();
    const int32_t y = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit || !room->model_data || has_way(*unit) || unit->moving || is_idle(*unit)) return true;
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
