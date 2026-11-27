#include "hotel/rooms/walking.hpp"

#include <utility>

#include "hotel/events.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

bool on_walk(Hotel&, Connection& c, Reader& r) {
    const int32_t x = r.i32();
    const int32_t y = r.i32();
    if (!r.ok()) return false;
    Room* room = c.user->room;
    RoomUnit* unit = room ? room->unit_of(*c.user) : nullptr;
    if (!unit || !room->model_data || unit->leaving_by_door) return true;
    if (x == unit->x && y == unit->y) return true;
    if (!is_tile(*room->model_data, x, y)) return true;
    if (is_idle(*unit)) un_idle(*room, *unit);
    walk_to(*room, *unit, x, y);
    return true;
}

void walk_to(Room& room, RoomUnit& unit, int32_t x, int32_t y) {
    unit.path = find_path(room, unit, x, y);
    if (unit.path.empty()) {
        unit.goal_x = unit.x;
        unit.goal_y = unit.y;
    } else {
        unit.goal_x = x;
        unit.goal_y = y;
    }
}

bool step_unit(Hotel& h, Room& room, RoomUnit& unit) {
    const RoomModel& m = *room.model_data;
    const bool changed = std::exchange(unit.status_changed, false);  // turned to look somewhere
    if (unit.path.empty()) {
        const bool arrived = std::exchange(unit.moving, false);  // arrived on the last tick
        return settle_unit(room, unit) || arrived || changed;
    }
    const int32_t w = m.width();
    uint16_t next = unit.path.back();
    int32_t nx = next % w, ny = next / w;
    if (unit.path.size() == 1 && has_other_unit(room, unit, nx, ny)) {  // someone is standing on the goal
        unit.path.clear();
        return std::exchange(unit.moving, false) || changed;
    }
    const int32_t dir = rotation_towards(unit.x, unit.y, nx, ny);
    if (!can_step(room, unit.x, unit.y, nx, ny, dir, unit.goal_x, unit.goal_y)) {  // the way changed: a new path, as Arcturus
        unit.path = find_path(room, unit, unit.goal_x, unit.goal_y);
        if (unit.path.empty()) return std::exchange(unit.moving, false) || changed;
        next = unit.path.back();
        nx = next % w;
        ny = next / w;
    }
    // Onto a chair or bed (the tallest chair where one can sit): no further than a step up from here (Arcturus's RoomUnit.cycle).
    const RoomItem* item = top_item_at(room, nx, ny);
    if (const RoomItem* chair = tallest_chair_at(room, nx, ny); chair && tile_state(room, nx, ny) == TileState::Sit) item = chair;
    if (nx == unit.goal_x && ny == unit.goal_y && tile_state(room, nx, ny) == TileState::Sit &&
        (!item || item->z - unit.z > MAXIMUM_STEP_HEIGHT)) {
        unit.path.clear();
        return std::exchange(unit.moving, false) || changed;
    }
    // Off the item it stands on, unless that item is under the next tile too (Arcturus's onWalkOff).
    const RoomItem* left = top_item_at(room, unit.x, unit.y);
    if (left && (left != item || !item_rect(*left).covers(nx, ny)))
        h.events.publish(h, UnitWalkedOff{room, unit, *find_item(room, left->id)});
    const bool walked_on = item && (item != left || !item_rect(*item).covers(unit.x, unit.y));
    unit.path.pop_back();
    unit.head_rotation = unit.body_rotation = rotation_towards(unit.x, unit.y, nx, ny);
    unit.prev_x = unit.x;
    unit.prev_y = unit.y;
    unit.prev_z = unit.z;
    unit.x = nx;
    unit.y = ny;
    unit.z = item ? item->z + (item->definition->allow_sit() || item->definition->allow_lay() ? 0 : item_height(*item))
                  : double(height_at(m, nx, ny));
    if (const RoomItem* magic = magic_tile_at(room, nx, ny)) unit.z = magic->z;
    if (unit.riding_pet) unit.z += 1;  // on its horse
    unit.moving = true;
    unit.sitting = false;  // standing up to walk
    unit.furni_sit.reset();
    unit.furni_lay.reset();
    unit.idle_ticks = 0;   // as Arcturus's RoomUnit.cycle, without telling anyone
    if (unit.is_user() && m.is_door(nx, ny)) {  // Arcturus kicks a user who walks onto the door, 500 ms later
        unit.leaving_by_door = true;
        unit.path.clear();
    }
    // Onto the item, from a tile it does not cover (Arcturus's onWalkOn; Arcturus calls it before the unit's new place is set).
    if (walked_on) h.events.publish(h, UnitWalkedOn{room, unit, *find_item(room, item->id)});
    return true;
}

}  // namespace hotel
