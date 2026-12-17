// Walking, as Arcturus's RoomUserWalkEvent and RoomUnit.cycle: a walk request sets a goal and finds a path (hotel/rooms/
// pathfinding.hpp); on every room tick (hotel/rooms/cycle.hpp) each walking unit takes one step, re-checked as it is taken.
#pragma once

#include <optional>
#include <utility>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

// [int32 x][int32 y]: starts a rooms.Walk (hotel/rooms/sequences.hpp), walked to from the next tick once it commits.
bool on_walk(Hotel& h, Connection& c, Reader& r);
// rooms.Walk's own participants: the room's checks.
void listen_walking(Hotel& h);

// Arcturus's setGoalLocation: the unit walks to (x, y) from where it stands, on a new path; with none, its goal is where it stands.
// Drops a click not yet walked to (want_to_walk).
void walk_to(Room& room, RoomUnit& unit, int32_t x, int32_t y);
// A user's click: walk_to (x, y) on the next tick, before its step, so the path is found once however many clicks come between
// two ticks, and never in the packet's handler. Arcturus finds it at once; the client sees it the same, on the tick's status.
void want_to_walk(RoomUnit& unit, int32_t x, int32_t y);
// On its way somewhere: a path to walk, or a click to walk to (Arcturus's path not empty, for a user).
inline bool has_way(const RoomUnit& u) { return !u.path.empty() || u.wanted.has_value(); }

// The unit's part of a room tick: its next step, or its stop. True when its status changed (a step, an arrival, a turn of the head
// asked for since the last tick), for the tick's RoomUserStatus. A step tells UnitWalkedOff and UnitWalkedOn (hotel/events.hpp), for
// the items under the unit.
bool step_unit(Hotel& h, Room& room, RoomUnit& unit);

// The tile in front of (x, y), turned rotation (Arcturus's getTileInFront).
std::pair<int32_t, int32_t> tile_in_front(int32_t x, int32_t y, int32_t rotation);
// Arcturus's RoomTile.isWalkable with an OPEN state: an open tile on the model, whoever stands on it.
bool open_tile(const Room& room, int32_t x, int32_t y);
// Arcturus's getClosestAdjacentTile, diagonals too: of the open tiles around (x, y), with no user on them but walker, the nearest to
// walker; none when there is none.
std::optional<std::pair<int32_t, int32_t>> closest_adjacent_tile(const Room& room, const RoomUnit& walker, int32_t x, int32_t y);

}  // namespace hotel
