// Where a unit may step, and the way to a tile, as Arcturus's RoomLayout: a step climbs at most 1 (its 1.1) and falls any height;
// a diagonal needs one of the two tiles beside it; another unit's tile is avoided more than 2 tiles from the door, and when that
// leaves no path, only the goal's is (walking through others).
//
// The path is Arcturus's A*: a straight step costs 10 and a diagonal 14, and a tile's estimate adds 10 for each tile left to the goal
// along x and along y. That estimate overrates straight steps, so the path steps diagonally towards the goal first and then
// straight, the way Habbo walks; among equal tiles the first found is taken, neighbours in Arcturus's order. Not Arcturus's quirks:
// a tile it could not step onto from one side it never tries from another. The search needs, a tile, 4 bits (where it was reached
// from), its cost so far and a bit, and the tiles waiting, shared by all searches and only used during one; a search puts back only
// the tiles it reached, so a short walk in a big room costs a short search. A goal no step could end on (furniture, a wall, a tile
// another unit stands on) is refused before searching, with the answer the search would have given.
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
// One step from (x, y) to the neighbouring (nx, ny), in direction dir, for a unit going to (gx, gy): the tile exists, furniture
// does not block it (a chair or bed only as the goal), it is not too high to climb onto, and a diagonal has a tile beside it.
bool can_step(const Room& room, int32_t x, int32_t y, int32_t nx, int32_t ny, int32_t dir, int32_t gx, int32_t gy);

// The path for unit from where it stands to (x, y), as tile indices (y * width + x), the next tile last. Empty when
// there is no path, or the unit is already there.
std::vector<uint16_t> find_path(const Room& room, const RoomUnit& unit, int32_t x, int32_t y);

}  // namespace hotel
