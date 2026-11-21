#include "hotel/rooms/walking.hpp"

#include <utility>

#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

bool on_walk(Connection& c, Reader& r) {
    if (!c.authed) return true;
    const int32_t x = r.i32();
    const int32_t y = r.i32();
    if (!r.ok()) return false;
    Room* room = c.user->room;
    RoomUnit* unit = room ? room->unit_of(*c.user) : nullptr;
    if (!unit || !room->model_data || unit->leaving_by_door) return true;
    if (x == unit->x && y == unit->y) return true;
    if (!is_tile(*room->model_data, x, y)) return true;
    if (is_idle(*unit)) un_idle(*room, *unit);
    // Arcturus's setGoalLocation: a new path from here; with none, the goal is where the unit stands.
    unit->path = find_path(*room, *unit, x, y);
    if (unit->path.empty()) {
        unit->goal_x = unit->x;
        unit->goal_y = unit->y;
    } else {
        unit->goal_x = x;
        unit->goal_y = y;
    }
    return true;
}

bool step_unit(Room& room, RoomUnit& unit) {
    const RoomModel& m = *room.model_data;
    const bool changed = std::exchange(unit.status_changed, false);  // turned to look somewhere
    if (unit.path.empty()) {
        if (!unit.moving) return changed;
        unit.moving = false;  // arrived on the last tick
        return true;
    }
    const int32_t w = m.width();
    uint16_t next = unit.path.back();
    int32_t nx = next % w, ny = next / w;
    if (unit.path.size() == 1 && has_other_unit(room, unit, nx, ny)) {  // someone is standing on the goal
        unit.path.clear();
        return std::exchange(unit.moving, false) || changed;
    }
    const int32_t dir = rotation_towards(unit.x, unit.y, nx, ny);
    if (!can_step(m, unit.x, unit.y, nx, ny, dir)) {  // the way changed: a new path, as Arcturus
        unit.path = find_path(room, unit, unit.goal_x, unit.goal_y);
        if (unit.path.empty()) return std::exchange(unit.moving, false) || changed;
        next = unit.path.back();
        nx = next % w;
        ny = next / w;
    }
    unit.path.pop_back();
    unit.head_rotation = unit.body_rotation = rotation_towards(unit.x, unit.y, nx, ny);
    unit.prev_x = unit.x;
    unit.prev_y = unit.y;
    unit.prev_z = unit.z;
    unit.x = nx;
    unit.y = ny;
    unit.z = height_at(m, nx, ny);
    unit.moving = true;
    unit.sitting = false;  // standing up to walk
    unit.idle_ticks = 0;   // as Arcturus's RoomUnit.cycle, without telling anyone
    if (m.is_door(nx, ny)) {  // Arcturus kicks a user who walks onto the door, 500 ms later
        unit.leaving_by_door = true;
        unit.path.clear();
    }
    return true;
}

}  // namespace hotel
