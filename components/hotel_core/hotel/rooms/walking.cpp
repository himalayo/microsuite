#include "hotel/rooms/walking.hpp"
#include <algorithm>
#include <cmath>

#include <utility>

#include "hotel/events.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

// How long a turn of the rooms' background work runs before it lets packets and ticks in.
constexpr int64_t BACKGROUND_BUDGET_US = 500;

// A turn of the rooms' background work; another is posted while some is left.
void work(Hotel& h) {
    if (h.rooms.background.drain_for(h, BACKGROUND_BUDGET_US) && !platform::post([&h] { work(h); }))
        LOGW("rooms", "game thread queue full: the rooms' background work waits for housekeeping");
}

// A click's path, unless it has been found already (by the tick, or for a later click) or the click was dropped.
void find_wanted_path(Hotel& h, const PathWanted& e) {
    Room* room = h.rooms.find(e.room_id);
    RoomUnit* unit = room && room->model_data ? room->unit_by_id(e.unit_id) : nullptr;
    if (unit && unit->wanted) walk_to(*room, *unit, unit->wanted->first, unit->wanted->second);
}

// Arcturus's walk with cmdTeleport: straight onto the tile, at its height, whatever is between; Arcturus shows it rolling there
// (RoomUnitOnRollerComposer), here it is its status that shows it.
void teleport_to(Room& room, RoomUnit& unit, int32_t x, int32_t y) {
    if (!is_tile(*room.model_data, x, y)) return;
    unit.path.clear();
    unit.wanted.reset();
    unit.prev_x = unit.x, unit.prev_y = unit.y, unit.prev_z = unit.z;
    unit.x = unit.goal_x = x;
    unit.y = unit.goal_y = y;
    unit.z = tile_stack_height(room, x, y);
    unit.sitting = unit.laying = false;
    unit.furni_sit.reset();
    unit.furni_lay.reset();
    send_status(room, unit);
}

// ---- rooms.Walk (hotel/rooms/sequences.hpp) ----

struct Walker {
    Room* room = nullptr;
    RoomUnit* unit = nullptr;
};

Walker walker_of(Hotel& h, const RoomWalk& w) {
    User* u = h.users.find_by_id(w.user_id);
    Room* room = u ? u->room : nullptr;
    RoomUnit* unit = room && room->id == w.room_id && room->model_data ? room->unit_of(*u) : nullptr;
    return unit ? Walker{room, unit} : Walker{};
}

// Arcturus's RoomUserWalkEvent checks, in its order: frozen or on the way out, then (unless teleporting) a tile, not its own.
core::Reply on_checking(Hotel& h, RoomWalk& w, core::Ticket) {
    const Walker k = walker_of(h, w);
    if (!k.unit) return core::Reply::now();  // the re-check aborts it
    const RoomUnit& u = *k.unit;
    if (u.leaving_by_door) return core::Reply::now({core::Verdict::Cancel, WalkSequence::LEAVING});
    if (!u.can_walk) return core::Reply::now({core::Verdict::Cancel, WalkSequence::FROZEN});
    if (u.teleport) return core::Reply::now();
    if ((w.x == u.x && w.y == u.y) || !is_tile(*k.room->model_data, w.x, w.y))
        return core::Reply::now({core::Verdict::Cancel, WalkSequence::NOWHERE});
    return core::Reply::now();
}

}  // namespace

bool on_walk(Hotel& h, Connection& c, Reader& r) {
    const int32_t x = r.i32();
    const int32_t y = r.i32();
    if (!r.ok()) return false;
    Room* room = c.user->room;
    RoomUnit* unit = room ? room->unit_of(*c.user) : nullptr;
    if (!unit || !room->model_data) return true;
    h.rooms.walk.start(RoomWalk{.room_id = room->id, .user_id = c.user->id, .x = x, .y = y});
    return true;
}

bool WalkSequence::recheck(Hotel& h, const RoomWalk& w) { return walker_of(h, w).unit != nullptr; }

void WalkSequence::commit(Hotel& h, RoomWalk& w, const core::Outcome& outcome) {
    if (outcome.kind != core::Outcome::Kind::Committed) return;
    const Walker k = walker_of(h, w);
    if (!k.unit) return;
    if (k.unit->teleport) return teleport_to(*k.room, *k.unit, w.x, w.y);
    if (is_idle(*k.unit)) un_idle(*k.room, *k.unit);
    want_to_walk(h, *k.room, *k.unit, w.x, w.y);
}

void listen_walking(Hotel& h) {
    h.rooms.walk.join(WalkSequence::Step::Checking, on_checking);
    h.rooms.background.listen<PathWanted>(find_wanted_path);
    h.rooms.background.wake_with([&h] {
        if (!platform::post([&h] { work(h); }))
            LOGW("rooms", "game thread queue full: the rooms' background work waits for housekeeping");
    });
    h.events.listen<Housekeeping>([](Hotel& h, const Housekeeping&) { h.rooms.background.drain(h); });
}

void want_to_walk(Hotel& h, const Room& room, RoomUnit& unit, int32_t x, int32_t y) {
    const bool asked = unit.wanted.has_value();  // its path is asked for already: it finds this click instead
    unit.wanted = {x, y};
    if (!asked) h.rooms.background.publish(PathWanted{.room_id = room.id, .unit_id = unit.id});
}

void walk_to(Room& room, RoomUnit& unit, int32_t x, int32_t y) {
    unit.wanted.reset();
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
    if (unit.wanted) walk_to(room, unit, unit.wanted->first, unit.wanted->second);  // the last click since the last tick
    const bool changed = std::exchange(unit.status_changed, false);  // turned to look somewhere
    if (unit.path.empty()) {
        const bool arrived = std::exchange(unit.moving, false);  // arrived on the last tick
        return settle_unit(room, unit) || arrived || changed;
    }
    const int32_t w = m.width();
    if (unit.fast_walk && unit.path.size() > 1) unit.path.pop_back();  // two tiles a step, as Arcturus's fastWalk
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
        h.rooms.events.publish(h, UnitWalkedOff{room, unit, *find_item(room, left->id)});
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
    unit.laying = false;
    unit.furni_sit.reset();
    unit.furni_lay.reset();
    unit.idle_ticks = 0;   // as Arcturus's RoomUnit.cycle, without telling anyone
    if (unit.is_user() && m.is_door(nx, ny)) {  // Arcturus kicks a user who walks onto the door, 500 ms later
        unit.leaving_by_door = true;
        unit.path.clear();
    }
    // Onto the item, from a tile it does not cover (Arcturus's onWalkOn; Arcturus calls it before the unit's new place is set).
    if (walked_on) h.rooms.events.publish(h, UnitWalkedOn{room, unit, *find_item(room, item->id)});
    return true;
}

std::pair<int32_t, int32_t> tile_in_front(int32_t x, int32_t y, int32_t rotation) {
    constexpr int32_t DX[] = {0, 1, 1, 1, 0, -1, -1, -1}, DY[] = {-1, -1, 0, 1, 1, 1, 0, -1};
    const int32_t r = ((rotation % 8) + 8) % 8;
    return {x + DX[r], y + DY[r]};
}

bool open_tile(const Room& room, int32_t x, int32_t y) {
    return room.model_data && is_tile(*room.model_data, x, y) && tile_state(room, x, y) == TileState::Open;
}

std::optional<std::pair<int32_t, int32_t>> closest_adjacent_tile(const Room& room, const RoomUnit& walker, int32_t x, int32_t y) {
    constexpr int32_t AROUND[] = {4, 0, 2, 6, 1, 7, 3, 5};  // south, north, east, west, then the diagonals, as Arcturus lists them
    std::optional<std::pair<int32_t, int32_t>> goal;
    double best = 0;
    for (const int32_t rotation : AROUND) {
        const auto [tx, ty] = tile_in_front(x, y, rotation);
        if (!open_tile(room, tx, ty)) continue;
        const bool mine = walker.x == tx && walker.y == ty;
        if (!mine && std::ranges::any_of(room.units, [&](const RoomUnit& u) { return u.user && u.x == tx && u.y == ty; })) continue;
        const double d = std::hypot(double(tx - walker.x), double(ty - walker.y));
        if (!goal || d < best) goal = {tx, ty}, best = d;
    }
    return goal;
}

}  // namespace hotel
