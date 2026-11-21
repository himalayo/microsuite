// Walking, as Arcturus's RoomUserWalkEvent, RoomLayout.findPath and RoomUnit.cycle: a walk request sets a goal and finds a path;
// every room tick (500 ms) each walking unit takes one step, re-checked as it is taken, and everyone in the room gets one
// RoomUserStatus with the units that changed.
//
// The path is the fewest steps, found by breadth-first search: every step takes one tick, diagonal or straight, so that is also
// the fastest. Arcturus's A* weighs diagonals 14 to straight 10, which only picks among equally fast paths; here straight steps are
// tried first, which comes close. The search needs 4 bits a tile (where each tile was reached from) and a queue of tile indices,
// shared by all searches and only used during one.
#pragma once

#include <cstdint>
#include <vector>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

constexpr int64_t ROOM_TICK_US = 500000;  // Arcturus's room cycle

// [int32 x][int32 y]
bool on_walk(Connection& c, Reader& r);

// The way from (x1, y1) to (x2, y2), 0 north and clockwise to 7, as Arcturus's Rotation.Calculate.
int32_t rotation_towards(int32_t x1, int32_t y1, int32_t x2, int32_t y2);

// One tick of every occupied room. Called every ROOM_TICK_US by the platform's timer, on the game thread.
void cycle_rooms();

// The fewest-steps path for unit from where it stands to (x, y), as find_path writes it (the next tile last), with Arcturus's
// rules: a step climbs at most 1 (its 1.1), falls any height; a diagonal needs one of the two tiles beside it; another unit's tile is
// avoided more than 2 tiles from the door, and when that leaves no path, only the goal's is (walking through others). Empty when
// there is no path. For the tests.
std::vector<uint16_t> find_path(const Room& room, const RoomUnit& unit, int32_t x, int32_t y);

}  // namespace hotel
