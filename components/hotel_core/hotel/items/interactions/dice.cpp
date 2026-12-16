// Dice (Arcturus's InteractionDice) and the wheel of fortune (InteractionColorWheel): rolled or spun, their state is -1 until they land
// on a random one a few room ticks later.
#include <algorithm>
#include <cstdint>
#include <string>

#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"

namespace hotel::items::interactions {

namespace {

constexpr int32_t DICE_ROLL_TICKS = 3;   // Arcturus lands a dice 1.5 s after it is rolled
constexpr int32_t WHEEL_SPIN_TICKS = 6;  // and stops a wheel 3 s after it is spun
constexpr std::string_view ROLLING = "-1";

class Dice : public Flagged {
public:
    Dice() : Flagged({.usable = Usable::Always, .steps_on_click = false}) {}
    bool walkable(const RoomItem&) const override { return false; }
};

const Flagged WHEEL{{.steps_on_click = false}};

bool rolls(const RoomItem& item) { return is(item, dice()) || is(item, WHEEL); }

// RandomDiceNumber: a state from 1 to the item's states.
void land(RoomItem& item) {
    item.ticks = 0;
    item.extradata = std::to_string(random_below(std::max<int32_t>(1, item.definition->state_count())) + 1);
}

void on_ticked(Hotel& h, const RoomTicked& e) {
    for (RoomItem& item : e.room.items) {
        if (item.ticks <= 0 || !rolls(item) || --item.ticks > 0) continue;
        land(item);
        h.rooms.changed(e.room);
        update_item(e.room, item);
    }
}

// Still rolling as the room empties: it lands, though nobody is there to see it.
void on_unloading(Hotel& h, const RoomItemsUnloading& e) {
    for (RoomItem& item : e.room.items) {
        if (item.ticks <= 0 || !rolls(item)) continue;
        land(item);
        h.rooms.changed(e.room);
    }
}

// The dice the user stands next to.
ItemInRoom dice_at_hand(User& u, int32_t id) {
    ItemInRoom at = item_of(u, id, dice());
    if (!at.unit || !next_to(*at.item, *at.unit)) return {};
    return at;
}

}  // namespace

const Interaction& dice() {
    static const Dice d;
    return d;
}

const Interaction& color_wheel() { return WHEEL; }

void listen_dice(RoomEvents& events) {
    events.listen<RoomTicked>(on_ticked);
    events.listen<RoomItemsUnloading>(on_unloading);
}

}  // namespace hotel::items::interactions

namespace hotel::items {

using namespace interactions;

bool on_roll_dice(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    ItemInRoom at = dice_at_hand(*c.user, id);
    if (!at.item || at.item->extradata == ROLLING) return true;
    at.item->extradata = ROLLING;
    at.item->ticks = DICE_ROLL_TICKS;
    h.rooms.changed(*at.room);
    update_item_state(*at.room, *at.item);
    return true;
}

bool on_close_dice(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    ItemInRoom at = dice_at_hand(*c.user, id);
    if (!at.item || at.item->extradata == ROLLING) return true;
    at.item->extradata = "0";
    h.rooms.changed(*at.room);
    update_item(*at.room, *at.item);
    return true;
}

bool on_spin_color_wheel(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    ItemInRoom at = item_for_rights(*c.user, id, &color_wheel());
    if (!at.item || at.item->extradata == ROLLING) return true;
    at.item->extradata = ROLLING;
    at.item->ticks = WHEEL_SPIN_TICKS;
    h.rooms.changed(*at.room);
    update_item(*at.room, *at.item);
    return true;
}

}  // namespace hotel::items
