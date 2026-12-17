#include "hotel/rooms/hand_items.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/clock.hpp"
#include "hotel/events.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/rooms/walking.hpp"

namespace hotel {

namespace {

constexpr double CLOSE_ENOUGH = 1.45;  // RoomUnitWalkToRoomUnit's: any tile around, diagonals too

int64_t now_s() { return core::now_us() / core::US_PER_S; }

RoomUnit* unit_by_id(Room& room, int32_t id) {
    for (RoomUnit& u : room.units)
        if (u.id == id) return &u;
    return nullptr;
}

// HabboGiveHandItemToHabbo: what the giver carries goes to the target, who turns to the giver.
void hand_over(Room& room, RoomUnit& giver, RoomUnit& target) {
    const int32_t item = giver.hand_item;
    if (item <= 0) return;
    give_hand_item(room, giver, 0);
    target.head_rotation = target.body_rotation = rotation_towards(target.x, target.y, giver.x, giver.y);
    target.status_changed = true;
    if (target.user) send_to(*target.user, RoomUnitValueComposer{packets::out::HAND_ITEM_RECEIVED, giver.id, item});
    give_hand_item(room, target, item);
}

// One run of RoomUnitWalkToRoomUnit: the giver heads for the tile next to the target nearest to them; once close enough, or with no
// way closer, hands over. False when the walk is over (handed over, or given up).
bool advance(Room& room, Room::HandOver& w, bool started) {
    RoomUnit* giver = unit_by_id(room, w.giver);
    RoomUnit* target = unit_by_id(room, w.target);
    if (!giver || !target) return false;
    // Walked elsewhere, or clicked to (a click is walked to after this, on the tick's steps): called off.
    if (started && (giver->wanted || giver->goal_x != w.goal_x || giver->goal_y != w.goal_y)) return false;
    bool way = false;
    if (const auto goal = closest_adjacent_tile(room, *giver, target->x, target->y)) {
        walk_to(room, *giver, goal->first, goal->second);
        w.goal_x = giver->goal_x, w.goal_y = giver->goal_y;
        way = !giver->path.empty();
    }
    if (way && std::hypot(double(giver->x - target->x), double(giver->y - target->y)) > CLOSE_ENOUGH) return true;
    hand_over(room, *giver, *target);
    return false;
}

void on_steps_shown(Hotel&, const StepsShown& e) {
    std::erase_if(e.room.hand_overs, [&e](Room::HandOver& w) { return !advance(e.room, w, true); });
}

void on_ticked(Hotel&, const RoomTicked& e) {
    const int64_t now = now_s();
    for (RoomUnit& u : e.room.users())
        if (u.hand_item > 0 && now - u.hand_item_since_s > HAND_ITEM_S) give_hand_item(e.room, u, 0);
}

}  // namespace

void give_hand_item(Room& room, RoomUnit& unit, int32_t item) {
    unit.hand_item = item;
    unit.hand_item_since_s = now_s();
    send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_HAND_ITEM, unit.id, item});
}

bool on_give_hand_item(Hotel&, Connection& c, Reader& r) {
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me) return true;
    RoomUnit* target = nullptr;
    for (RoomUnit& u : room->users())
        if (u.user->id == user_id) target = &u;
    if (!target) return true;
    std::erase_if(room->hand_overs, [me](const Room::HandOver& w) { return w.giver == me->id; });
    Room::HandOver w{me->id, target->id};
    if (advance(*room, w, false)) room->hand_overs.push_back(w);
    return true;
}

bool on_drop_hand_item(Hotel&, Connection& c, Reader&) {
    const auto [room, me] = in_room(c);
    if (!me) return true;
    me->hand_item = 0;
    un_idle(*room, *me);
    give_hand_item(*room, *me, 0);
    return true;
}

void listen_hand_items(Hotel& h) {
    h.rooms.events.listen<StepsShown>(on_steps_shown);
    h.rooms.events.listen<RoomTicked>(on_ticked);
}

}  // namespace hotel
