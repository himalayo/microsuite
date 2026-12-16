// Vending machines (Arcturus's InteractionVendingMachine and InteractionNoSidesVendingMachine): clicked, the user walks to where it
// serves from (the tile in front of it or its own; any tile around one without sides), and once there it opens, they turn to it, and
// 1.5 s later they are handed one of its drinks at random (and wear its effect for their gender, when it has one); 0.5 s after that
// it closes. The countdown is the room's ticks; a room unloaded meanwhile serves nobody and closes.
//
// Not here: the wired "state changed" trigger it sets off, as Arcturus's does (hotel/wired/ has no such trigger yet).
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/common/random.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/hand_items.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/rooms/walking.hpp"

namespace hotel::items::interactions {

namespace {

constexpr int32_t SERVE_TICKS = 3;  // 1.5 s
constexpr int32_t CLOSE_TICKS = 1;  // 0.5 s more

using Tile = std::pair<int32_t, int32_t>;

class VendingMachine : public Flagged {
public:
    explicit VendingMachine(bool sides) : Flagged({.usable = Usable::Always, .usage_two = true, .steps_on_click = false}), sides_(sides) {}
    // getActivatorTiles: the tiles on the room's map it serves to.
    std::vector<Tile> activator_tiles(const Room& room, const RoomItem& item) const {
        std::vector<Tile> tiles;
        const auto add = [&](int32_t x, int32_t y) {
            if (room.model_data && is_tile(*room.model_data, x, y)) tiles.emplace_back(x, y);
        };
        if (sides_) {
            const auto [fx, fy] = tile_in_front(item.x, item.y, item.rotation);
            add(fx, fy);
            add(item.x, item.y);
        } else {
            for (int32_t dx = -1; dx <= 1; dx++)
                for (int32_t dy = -1; dy <= 1; dy++) add(item.x + dx, item.y + dy);
        }
        return tiles;
    }
private:
    bool sides_;
};

const VendingMachine& machine(const RoomItem& item) { return static_cast<const VendingMachine&>(item.interaction()); }

bool is_vending(const RoomItem& item) { return is(item, vending_machine()) || is(item, vending_machine_no_sides()); }

RoomUnit* unit_by_id(Room& room, int32_t id) {
    for (RoomUnit& u : room.units)
        if (u.id == id) return &u;
    return nullptr;
}

void set_open(Room& room, RoomItem& item, bool open) {
    item.extradata = open ? "1" : "0";
    update_item(room, item);
}

// useVendingMachine: it opens, the user turns to it (standing still, not sitting or lying, and facing well away), and it serves soon.
void use(Room& room, RoomItem& item, RoomUnit& unit) {
    set_open(room, item, true);
    const bool still = unit.path.empty() && !unit.moving && !unit.sitting && !unit.furni_sit && !unit.furni_lay;
    const int32_t towards = rotation_towards(unit.x, unit.y, item.x, item.y);
    if (still && std::abs(unit.body_rotation - towards) > 1) {
        unit.head_rotation = unit.body_rotation = towards;
        unit.status_changed = true;
    }
    room.vending_uses.push_back({unit.id, item.id, SERVE_TICKS});
}

void on_clicked(Hotel&, const FurnitureClicked& e) {
    if (!is_vending(e.item)) return;
    RoomUnit* unit = e.room.unit_of(e.user);
    if (!unit) return;
    const std::vector<Tile> tiles = machine(e.item).activator_tiles(e.room, e.item);
    if (tiles.empty()) return;
    for (const Tile& t : tiles)
        if (unit->x == t.first && unit->y == t.second) return use(e.room, e.item, *unit);
    // The nearest it serves to that one can stand or sit on.
    std::optional<Tile> goal;
    double best = 0;
    for (const Tile& t : tiles) {
        const TileState state = tile_state(e.room, t.first, t.second);
        if (state != TileState::Open && state != TileState::Sit) continue;
        const double d = std::hypot(double(t.first - unit->x), double(t.second - unit->y));
        if (!goal || d < best) goal = t, best = d;
    }
    if (!goal) return;
    walk_to(e.room, *unit, goal->first, goal->second);
    std::erase_if(e.room.vending_walks, [unit](const Room::VendingWalk& w) { return w.unit == unit->id; });
    e.room.vending_walks.push_back({unit->id, e.item.id, goal->first, goal->second});  // no way there: dropped next tick
}

// Those walking up to one (RoomUnitWalkToLocation): served once there; not when they stop short or walk elsewhere.
void on_steps_shown(Hotel&, const StepsShown& e) {
    std::vector<std::pair<int32_t, int32_t>> arrived;  // unit, item
    std::erase_if(e.room.vending_walks, [&](const Room::VendingWalk& w) {
        RoomUnit* unit = unit_by_id(e.room, w.unit);
        RoomItem* item = find_item(e.room, w.item);
        if (!unit || !item || !is_vending(*item) || unit->goal_x != w.goal_x || unit->goal_y != w.goal_y) return true;
        if (!unit->path.empty() || unit->moving) return false;
        if (unit->x == w.goal_x && unit->y == w.goal_y) arrived.emplace_back(w.unit, w.item);
        return true;
    });
    for (const auto& [unit_id, item_id] : arrived) {
        RoomUnit* unit = unit_by_id(e.room, unit_id);
        RoomItem* item = find_item(e.room, item_id);
        if (unit && item) use(e.room, *item, *unit);
    }
}

void on_ticked(Hotel&, const RoomTicked& e) {
    Room& room = e.room;
    if (room.vending_uses.empty()) return;
    std::vector<Room::VendingUse> due;
    for (Room::VendingUse& use : room.vending_uses)
        if (--use.ticks == 0) due.push_back(use);
    std::erase_if(room.vending_uses, [](const Room::VendingUse& u) { return u.ticks == 0; });
    for (Room::VendingUse& use : due) {
        RoomItem* item = find_item(room, use.item);
        if (!item || !is_vending(*item)) continue;
        if (use.unit < 0) {  // served: it closes
            if (item->extradata == "1") set_open(room, *item, false);
            continue;
        }
        if (RoomUnit* unit = unit_by_id(room, use.unit)) {
            const std::vector<int32_t>& drinks = item->definition->vending_ids();
            if (!drinks.empty()) give_hand_item(room, *unit, drinks[size_t(random_below(int32_t(drinks.size())))]);
            if (unit->user) {
                const bool male = unit->user->gender() == "M";
                const int32_t effect = male ? item->definition->effect_male() : item->definition->effect_female();
                if (effect > 0) give_effect(room, *unit, effect, EFFECT_FOR_EVER, core::now_us() / core::US_PER_S);
            }
        }
        room.vending_uses.push_back({-1, use.item, CLOSE_TICKS});
    }
}

// The room empties: nobody is served, and those open close.
void on_unloading(Hotel&, const RoomItemsUnloading& e) {
    for (const Room::VendingUse& use : e.room.vending_uses)
        if (RoomItem* item = find_item(e.room, use.item); item && item->extradata == "1") item->extradata = "0";
    e.room.vending_uses.clear();
    e.room.vending_walks.clear();
}

}  // namespace

const Interaction& vending_machine() {
    static const VendingMachine m{true};
    return m;
}

const Interaction& vending_machine_no_sides() {
    static const VendingMachine m{false};
    return m;
}

void listen_vending(RoomEvents& events) {
    events.listen<FurnitureClicked>(on_clicked);
    events.listen<StepsShown>(on_steps_shown);
    events.listen<RoomTicked>(on_ticked);
    events.listen<RoomItemsUnloading>(on_unloading);
}

}  // namespace hotel::items::interactions
