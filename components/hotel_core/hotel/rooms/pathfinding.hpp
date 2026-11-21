// Where a unit may step, and the way to a tile, as Arcturus's RoomLayout: a step climbs at most 1 (its 1.1) and falls any height;
// a diagonal needs one of the two tiles beside it; another unit's tile is avoided more than 2 tiles from the door, and when that
// leaves no path, only the goal's is (walking through others).
//
// The path is the fewest steps, found by breadth-first search: every step takes one tick, diagonal or straight, so that is also
// the fastest. Arcturus's A* weighs diagonals 14 to straight 10, which only picks among equally fast paths; here straight steps are
// tried first, which comes close. The search needs 4 bits a tile (where each tile was reached from) and a queue of tile indices,
// shared by all searches and only used during one.
#pragma once

#include <cstdint>
#include <vector>

#include "hotel/rooms/models.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

// The way from (x1, y1) to (x2, y2), 0 north and clockwise to 7, as Arcturus's Rotation.Calculate.
int32_t rotation_towards(int32_t x1, int32_t y1, int32_t x2, int32_t y2);

// Whether a unit can stand on the tile: Arcturus's OPEN tiles, and the door (opened even when drawn as 'x').
bool is_tile(const RoomModel& m, int32_t x, int32_t y);
// The height a unit stands at there: the door's own for the door.
int32_t height_at(const RoomModel& m, int32_t x, int32_t y);
// Someone other than self stands on the tile.
bool has_other_unit(const Room& room, const RoomUnit& self, int32_t x, int32_t y);
// One step from (x, y) to the neighbouring (nx, ny), in direction dir: the tile exists, is not too high, and a diagonal has a tile
// beside it.
bool can_step(const RoomModel& m, int32_t x, int32_t y, int32_t nx, int32_t ny, int32_t dir);

// The fewest-steps path for unit from where it stands to (x, y), as tile indices (y * width + x), the next tile last. Empty when
// there is no path, or the unit is already there.
std::vector<uint16_t> find_path(const Room& room, const RoomUnit& unit, int32_t x, int32_t y);

}  // namespace hotel
