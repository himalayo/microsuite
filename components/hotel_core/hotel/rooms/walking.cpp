#include "hotel/rooms/walking.hpp"

#include "hotel/rooms/actions.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

int32_t rotation_towards(int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    if (x1 > x2 && y1 > y2) return 7;
    if (x1 < x2 && y1 < y2) return 3;
    if (x1 > x2 && y1 < y2) return 5;
    if (x1 < x2 && y1 > y2) return 1;
    if (x1 > x2) return 6;
    if (x1 < x2) return 2;
    if (y1 < y2) return 4;
    return 0;
}

namespace {

// Directions, as Arcturus's rotations: 0 north (y - 1), clockwise. Straight ones first, so the search prefers them.
constexpr int8_t DX[] = {0, 1, 1, 1, 0, -1, -1, -1};
constexpr int8_t DY[] = {-1, -1, 0, 1, 1, 1, 0, -1};
constexpr uint8_t SEARCH_ORDER[] = {0, 2, 4, 6, 1, 3, 5, 7};
constexpr uint8_t UNVISITED = 0xF;
constexpr uint8_t START = 8;

int32_t rotation(int32_t x1, int32_t y1, int32_t x2, int32_t y2) { return rotation_towards(x1, y1, x2, y2); }

// The search's scratch: a nibble per tile, and the queue. Grown to the biggest room searched, kept for the next search.
std::vector<uint8_t> g_came_from;
std::vector<uint16_t> g_queue;

uint8_t came_from(uint32_t i) { return (g_came_from[i / 2] >> (i % 2 * 4)) & 0xF; }
void set_came_from(uint32_t i, uint8_t v) {
    uint8_t& b = g_came_from[i / 2];
    b = uint8_t((b & ~(0xF << (i % 2 * 4))) | (v << (i % 2 * 4)));
}

// Whether a unit can stand on the tile: Arcturus's OPEN tiles, and the door (opened even when drawn as 'x').
bool is_tile(const RoomModel& m, int32_t x, int32_t y) { return m.is_door(x, y) || m.tile_height(x, y) >= 0; }
int32_t height_at(const RoomModel& m, int32_t x, int32_t y) { return m.is_door(x, y) ? m.door_z() : m.tile_height(x, y); }

bool has_other_unit(const Room& room, const RoomUnit& self, int32_t x, int32_t y) {
    for (const RoomUnit& u : room.units)
        if (&u != &self && u.x == x && u.y == y) return true;
    return false;
}

// One step from (x, y) to (nx, ny), in direction dir: the tile exists, is not too high, and a diagonal has a tile beside it.
bool can_step(const RoomModel& m, int32_t x, int32_t y, int32_t nx, int32_t ny, int32_t dir) {
    if (!is_tile(m, nx, ny)) return false;
    if (height_at(m, nx, ny) - height_at(m, x, y) > 1) return false;  // Arcturus's MAXIMUM_STEP_HEIGHT, 1.1
    if (dir % 2 == 1 && !is_tile(m, x + DX[dir], y) && !is_tile(m, x, y + DY[dir])) return false;
    return true;
}

// Arcturus's findPath, as one breadth-first search: walk_through lets units' tiles be crossed, all but the goal's.
std::vector<uint16_t> search(const Room& room, const RoomUnit& unit, int32_t gx, int32_t gy, bool walk_through) {
    const RoomModel& m = *room.model_data;
    const int32_t w = m.width();
    const uint32_t tiles = uint32_t(w) * uint32_t(m.height());
    g_came_from.assign((tiles + 1) / 2, 0xFF);
    g_queue.clear();
    g_queue.reserve(tiles);
    const auto index = [w](int32_t x, int32_t y) { return uint16_t(y * w + x); };
    const auto blocked_by_unit = [&](int32_t x, int32_t y) {
        const int32_t dx = x - m.door_x(), dy = y - m.door_y();
        if (dx * dx + dy * dy <= 4 || !has_other_unit(room, unit, x, y)) return false;  // within 2 of the door: never blocked
        return !walk_through || (x == gx && y == gy);
    };
    set_came_from(index(unit.x, unit.y), START);
    g_queue.push_back(index(unit.x, unit.y));
    for (size_t head = 0; head < g_queue.size(); head++) {
        const int32_t x = g_queue[head] % w, y = g_queue[head] / w;
        if (x == gx && y == gy) {
            std::vector<uint16_t> path;  // from the goal back: the next step ends up last
            for (uint32_t i = g_queue[head]; came_from(i) != START;) {
                path.push_back(uint16_t(i));
                const uint8_t d = came_from(i);
                i = index(int32_t(i % uint32_t(w)) - DX[d], int32_t(i / uint32_t(w)) - DY[d]);
            }
            return path;
        }
        for (const uint8_t d : SEARCH_ORDER) {
            const int32_t nx = x + DX[d], ny = y + DY[d];
            if (nx < 0 || ny < 0 || nx >= w || ny >= m.height() || came_from(index(nx, ny)) != UNVISITED) continue;
            if (!can_step(m, x, y, nx, ny, d) || blocked_by_unit(nx, ny)) continue;
            set_came_from(index(nx, ny), d);
            g_queue.push_back(index(nx, ny));
        }
    }
    return {};
}

}  // namespace

std::vector<uint16_t> find_path(const Room& room, const RoomUnit& unit, int32_t x, int32_t y) {
    if (!room.model_data || (x == unit.x && y == unit.y)) return {};
    std::vector<uint16_t> path = search(room, unit, x, y, false);
    if (path.empty()) path = search(room, unit, x, y, true);  // the room's allow_walkthrough, on by default
    return path;
}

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

namespace {

// One unit's tick, as Arcturus's cycleRoomUnit and RoomUnit.cycle: true when its status changed.
bool cycle_unit(Room& room, RoomUnit& unit) {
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
    const int32_t dir = rotation(unit.x, unit.y, nx, ny);
    if (!can_step(m, unit.x, unit.y, nx, ny, dir)) {  // the way changed: a new path, as Arcturus
        unit.path = find_path(room, unit, unit.goal_x, unit.goal_y);
        if (unit.path.empty()) return std::exchange(unit.moving, false) || changed;
        next = unit.path.back();
        nx = next % w;
        ny = next / w;
    }
    unit.path.pop_back();
    unit.head_rotation = unit.body_rotation = rotation(unit.x, unit.y, nx, ny);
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

bool g_odd_tick = false;  // flood counts go down every other tick, once a second

void cycle_room(Room& room) {
    // First those who stepped onto the door on the last tick: out, to the hotel view.
    for (size_t i = room.units.size(); i-- > 0;)
        if (room.units[i].leaving_by_door) leave_room(*room.units[i].user, true);
    if (room.units.empty() || !room.model_data) return;
    // Idling, and the chat flood count (Arcturus's per-user part of the room cycle); those idle too long go after this tick.
    std::vector<User*> idle_out;
    for (RoomUnit& u : room.units) {
        if (tick_idle(room, u)) idle_out.push_back(u.user);
        if (g_odd_tick) forget_chat(*u.user);
    }
    // Signs: each shown once, in a status of its own, then dropped (Arcturus's cycleRoomUnit).
    for (size_t i = 0; i < room.units.size(); i++) {
        if (!room.units[i].sign) continue;
        const uint16_t only[] = {uint16_t(i)};
        send_room(room, RoomUserStatusComposer{room.units, only});
        room.units[i].sign.reset();
    }
    std::vector<uint16_t> updated;
    for (size_t i = 0; i < room.units.size(); i++)
        if (cycle_unit(room, room.units[i])) updated.push_back(uint16_t(i));
    if (!updated.empty()) {
        send_room(room, RoomUserStatusComposer{room.units, updated});
        for (const uint16_t i : updated) {  // as Arcturus's composer: the next status starts from here
            RoomUnit& u = room.units[i];
            u.prev_x = u.x;
            u.prev_y = u.y;
            u.prev_z = u.z;
        }
    }
    for (User* u : idle_out) leave_room(*u, true);
}

}  // namespace

void cycle_rooms() {
    g_odd_tick = !g_odd_tick;
    for (Room& room : g_rooms.all())
        if (!room.units.empty()) cycle_room(room);
}

}  // namespace hotel
