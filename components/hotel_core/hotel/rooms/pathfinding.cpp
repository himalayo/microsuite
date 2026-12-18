#include "hotel/rooms/pathfinding.hpp"

#include <algorithm>
#include <cstdlib>
#include <functional>

#include "hotel/rooms/furniture.hpp"

namespace hotel {

namespace {

// Directions, as Arcturus's rotations: 0 north (y - 1), clockwise.
constexpr int8_t DX[] = {0, 1, 1, 1, 0, -1, -1, -1};
constexpr int8_t DY[] = {-1, -1, 0, 1, 1, 1, 0, -1};
// The order the search looks at a tile's neighbours, as Arcturus's getAdjacent: west, east, north, south, then south-east,
// north-west, south-west, north-east. Among equally good tiles the first found is taken, so this breaks ties.
constexpr uint8_t SEARCH_ORDER[] = {6, 2, 0, 4, 3, 7, 5, 1};
constexpr uint32_t STRAIGHT_COST = 10, DIAGONAL_COST = 14;  // Arcturus's BASICMOVEMENTCOST and DIAGONALMOVEMENTCOST
constexpr uint8_t START = 8;
constexpr uint16_t NO_COST = 0xFFFF;

// A tile waiting in the search: the cheapest estimate first, then the first queued.
struct Open {
    uint32_t estimate;
    uint32_t order;
    uint16_t tile;
    bool operator>(const Open& o) const { return estimate != o.estimate ? estimate > o.estimate : order > o.order; }
};

// The search's scratch, grown to the biggest room searched and kept for the next search: a nibble per tile (the direction it was
// reached in), its cost so far, whether it is done, and the tiles waiting. Between searches every tile is as new (no direction,
// NO_COST, not done): a search puts back the tiles it reached (g_reached), so it never clears the room's worth.
std::vector<uint8_t> g_came_from;
std::vector<uint16_t> g_cost;
std::vector<uint8_t> g_done;
std::vector<Open> g_open;
std::vector<uint16_t> g_reached;
// The tiles other units stand on, a bit each, marked as a search starts (OthersMarked) and put back as it ends: the search asks of
// every tile it looks at, and the room's units are walked once, not once a tile.
std::vector<uint8_t> g_others;
std::vector<uint16_t> g_others_marked;
int32_t g_others_width = 0;  // the room's searched, 0 between searches

uint8_t came_from(uint32_t i) { return (g_came_from[i / 2] >> (i % 2 * 4)) & 0xF; }
void set_came_from(uint32_t i, uint8_t v) {
    uint8_t& b = g_came_from[i / 2];
    b = uint8_t((b & ~(0xF << (i % 2 * 4))) | (v << (i % 2 * 4)));
}
bool done(uint32_t i) { return g_done[i / 8] >> (i % 8) & 1; }
void set_done(uint32_t i) { g_done[i / 8] = uint8_t(g_done[i / 8] | 1 << (i % 8)); }

}  // namespace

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

bool is_tile(const RoomModel& m, int32_t x, int32_t y) { return m.is_door(x, y) || m.tile_height(x, y) >= 0; }
int32_t height_at(const RoomModel& m, int32_t x, int32_t y) { return m.is_door(x, y) ? m.door_z() : m.tile_height(x, y); }

bool has_other_unit(const Room& room, const RoomUnit& self, int32_t x, int32_t y) {
    for (const RoomUnit& u : room.units)
        if (&u != &self && u.x == x && u.y == y) return true;
    return false;
}

bool can_step(const Room& room, int32_t x, int32_t y, int32_t nx, int32_t ny, int32_t dir, int32_t gx, int32_t gy) {
    const RoomModel& m = *room.model_data;
    if (!is_tile(m, nx, ny)) return false;
    const TileState state = tile_state(room, nx, ny);
    if (state == TileState::Invalid || state == TileState::Blocked) return false;
    if ((state == TileState::Sit || state == TileState::Lay) && (nx != gx || ny != gy)) return false;
    // Arcturus's MAXIMUM_STEP_HEIGHT: up onto an open tile; down any way (ALLOW_FALLING).
    if (state == TileState::Open && tile_stack_height(room, nx, ny) - tile_stack_height(room, x, y) > MAXIMUM_STEP_HEIGHT) return false;
    if (dir % 2 == 1 && !is_tile(m, x + DX[dir], y) && !is_tile(m, x, y + DY[dir])) return false;
    return true;
}

namespace {

// Marks the tiles of the units other than self in g_others for a search, and puts them back as it ends.
struct OthersMarked {
    OthersMarked(const Room& room, const RoomUnit& self) {
        const RoomModel& m = *room.model_data;
        g_others_width = m.width();
        for (const RoomUnit& u : room.units) {
            if (&u == &self || u.x < 0 || u.y < 0 || u.x >= m.width() || u.y >= m.height()) continue;
            const uint16_t i = uint16_t(u.y * m.width() + u.x);
            g_others[i / 8] = uint8_t(g_others[i / 8] | 1 << (i % 8));
            g_others_marked.push_back(i);
        }
    }
    ~OthersMarked() {
        for (const uint16_t i : g_others_marked) g_others[i / 8] = 0;
        g_others_marked.clear();
        g_others_width = 0;
    }
};

// has_other_unit, from g_others while a search has it marked and the tile is on the map.
bool other_unit_on(const Room& room, const RoomUnit& self, int32_t x, int32_t y) {
    const RoomModel& m = *room.model_data;
    if (g_others_width == 0 || x < 0 || y < 0 || x >= m.width() || y >= m.height()) return has_other_unit(room, self, x, y);
    const uint32_t i = uint32_t(y * m.width() + x);
    return g_others[i / 8] >> (i % 8) & 1;
}

// Puts back the tiles a search reached, as it ends.
struct PutBack {
    ~PutBack() {
        for (const uint16_t i : g_reached) {
            g_cost[i] = NO_COST;
            g_came_from[i / 2] = uint8_t(g_came_from[i / 2] | 0xF << (i % 2 * 4));
            g_done[i / 8] = uint8_t(g_done[i / 8] & ~(1 << (i % 8)));
        }
        g_reached.clear();
        g_open.clear();
    }
};

// Another unit stands on the tile, and the search may not cross it: more than 2 tiles from the door, and with walk_through only
// on the goal.
bool blocked_by_unit(const Room& room, const RoomUnit& unit, int32_t x, int32_t y, int32_t gx, int32_t gy, bool walk_through) {
    const RoomModel& m = *room.model_data;
    const int32_t dx = x - m.door_x(), dy = y - m.door_y();
    if (dx * dx + dy * dy <= 4 || !other_unit_on(room, unit, x, y)) return false;  // within 2 of the door: never blocked
    return !walk_through || (x == gx && y == gy);
}

// Whether the search could reach the goal at all: the last step is onto it from a tile beside it, the start or one the search could
// stand on, and that step allowed. Without one the search would look at every tile it can reach before giving up, which is what a
// click on furniture or a wall would cost. Only what the search itself checks, so a path it finds is never refused.
bool goal_has_way_in(const Room& room, const RoomUnit& unit, int32_t gx, int32_t gy, bool walk_through) {
    const RoomModel& m = *room.model_data;
    if (blocked_by_unit(room, unit, gx, gy, gx, gy, walk_through)) return false;
    for (uint8_t d = 0; d < 8; d++) {
        if (d % 2 && !room.move_diagonally) continue;
        const int32_t x = gx - DX[d], y = gy - DY[d];  // a step in direction d from (x, y) lands on the goal
        if (x < 0 || y < 0 || x >= m.width() || y >= m.height()) continue;
        if (x != unit.x || y != unit.y) {
            if (!is_tile(m, x, y)) continue;
            const TileState state = tile_state(room, x, y);
            if (state == TileState::Invalid || state == TileState::Blocked || state == TileState::Sit || state == TileState::Lay) continue;
            if (blocked_by_unit(room, unit, x, y, gx, gy, walk_through)) continue;
        }
        if (can_step(room, x, y, gx, gy, d, gx, gy)) return true;
    }
    return false;
}

// Arcturus's findPath, as one search: walk_through lets units' tiles be crossed, all but the goal's.
std::vector<uint16_t> search(const Room& room, const RoomUnit& unit, int32_t gx, int32_t gy, bool walk_through) {
    const RoomModel& m = *room.model_data;
    const int32_t w = m.width();
    const uint32_t tiles = uint32_t(w) * uint32_t(m.height());
    if (g_cost.size() < tiles) {  // grown as new: no direction, no cost, not done
        g_came_from.resize((tiles + 1) / 2, 0xFF);
        g_cost.resize(tiles, NO_COST);
        g_done.resize((tiles + 7) / 8, 0);
    }
    if (g_others.size() < (tiles + 7) / 8) g_others.resize((tiles + 7) / 8, 0);
    const OthersMarked others(room, unit);
    if (!goal_has_way_in(room, unit, gx, gy, walk_through)) return {};
    const PutBack put_back;
    const auto index = [w](int32_t x, int32_t y) { return uint16_t(y * w + x); };
    const auto estimate = [gx, gy](int32_t x, int32_t y, uint32_t cost) {
        return cost + STRAIGHT_COST * uint32_t(std::abs(x - gx) + std::abs(y - gy));
    };
    uint32_t queued = 0;
    const auto queue = [&](int32_t x, int32_t y, uint32_t cost) {
        const uint16_t i = index(x, y);
        if (g_cost[i] == NO_COST) g_reached.push_back(i);
        g_cost[i] = uint16_t(cost);
        g_open.push_back({estimate(x, y, cost), queued++, i});
        std::ranges::push_heap(g_open, std::greater<>{});
    };
    set_came_from(index(unit.x, unit.y), START);
    queue(unit.x, unit.y, 0);
    while (!g_open.empty()) {
        std::ranges::pop_heap(g_open, std::greater<>{});
        const uint16_t at = g_open.back().tile;
        g_open.pop_back();
        if (done(at)) continue;  // queued again when a cheaper way was found, and taken that way already
        set_done(at);
        const int32_t x = at % w, y = at / w;
        if (x == gx && y == gy) {
            std::vector<uint16_t> path;  // from the goal back: the next step ends up last
            for (uint32_t i = at; came_from(i) != START;) {
                path.push_back(uint16_t(i));
                const uint8_t d = came_from(i);
                i = index(int32_t(i % uint32_t(w)) - DX[d], int32_t(i / uint32_t(w)) - DY[d]);
            }
            return path;
        }
        for (const uint8_t d : SEARCH_ORDER) {
            if (d % 2 && !room.move_diagonally) continue;  // Arcturus's CANMOVEDIAGONALY: no diagonal steps (:diagonal)
            const int32_t nx = x + DX[d], ny = y + DY[d];
            if (nx < 0 || ny < 0 || nx >= w || ny >= m.height() || done(index(nx, ny))) continue;
            const uint32_t cost = g_cost[at] + (d % 2 ? DIAGONAL_COST : STRAIGHT_COST);
            if (cost >= g_cost[index(nx, ny)]) continue;
            if (!can_step(room, x, y, nx, ny, d, gx, gy) || blocked_by_unit(room, unit, nx, ny, gx, gy, walk_through)) continue;
            set_came_from(index(nx, ny), d);
            queue(nx, ny, cost);
        }
    }
    return {};
}

}  // namespace

std::vector<uint16_t> find_path(const Room& room, const RoomUnit& unit, int32_t x, int32_t y) {
    if (!room.model_data || (x == unit.x && y == unit.y)) return {};
    std::vector<uint16_t> path = search(room, unit, x, y, false);
    if (path.empty() && room.allow_walkthrough) path = search(room, unit, x, y, true);
    return path;
}

}  // namespace hotel
