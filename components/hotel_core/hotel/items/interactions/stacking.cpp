// Stack helpers (InteractionStackHelper) and magic tiles (InteractionTileWalkMagic), which set the height things stack at over them,
// and multiheight furniture (InteractionMultiHeight), as high as its state says.
#include <algorithm>
#include <cstdint>
#include <string>

#include "hotel/common/java.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/rooms/pathfinding.hpp"

namespace hotel::items::interactions {

namespace {

class Stacker : public Flagged {
public:
    explicit Stacker(StackRole role) : Flagged({.usable = Usable::Always, .steps_on_click = false}), role_(role) {}
    StackRole stack_role() const override { return role_; }
private:
    StackRole role_;
};

class MultiHeight : public Flagged {
public:
    MultiHeight() : Flagged({.steps_on_click = false}) {}
    // The height of its state, among the definition's multi_height values.
    double height(const RoomItem& item) const override {
        const auto& heights = item.definition->multi_heights();
        int32_t state = 0;
        if (heights.empty() || !java::parse_int(item.extradata.empty() ? "0" : item.extradata, state)) return Flagged::height(item);
        const int32_t n = int32_t(heights.size());
        return heights[size_t(((state % n) + n) % n)];
    }
};

// [int32 id][int32 height in hundredths]: Arcturus's StackHelperTileHeightComposer.
class StackHelperTileHeightComposer : public Composer {
public:
    StackHelperTileHeightComposer(int32_t id, int32_t height) : Composer(packets::out::STACK_HELPER_TILE_HEIGHT), id_(id), height_(height) {}
protected:
    void body(Writer& w) const override { w.i32(id_).i32(height_); }
private:
    int32_t id_, height_;
};

}  // namespace

const Interaction& stack_helper() {
    static const Stacker s{StackRole::Helper};
    return s;
}

const Interaction& walk_magic() {
    static const Stacker s{StackRole::WalkMagic};
    return s;
}

const Interaction& multi_height() {
    static const MultiHeight m;
    return m;
}

}  // namespace hotel::items::interactions

namespace hotel::items {

using namespace interactions;

bool on_stack_helper_height(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t asked = r.i32();
    if (!r.ok()) return false;
    ItemInRoom at = item_for_rights(*c.user, id);
    if (!at.item || at.item->interaction().stack_role() == StackRole::None) return true;
    Room& room = *at.room;
    RoomItem& item = *at.item;
    const Tiles tiles = map_tiles_of(room, item_rect(item));
    double hundredths = asked;
    if (asked == -100) {
        for (const auto& [x, y] : tiles) hundredths = std::max(hundredths, stack_height(room, x, y, &item) * 100);
    } else {
        const double floor = on_map(room, item.x, item.y) ? height_at(*room.model_data, item.x, item.y) * 100.0 : 0;
        hundredths = std::min(std::max(hundredths, floor), MAXIMUM_FURNI_HEIGHT * 100);
    }
    const double height = hundredths >= 0 ? hundredths / 100.0 : 0;
    item.z = height;
    item.extradata = std::to_string(int32_t(height * 100));
    h.rooms.changed(room);
    if (item.interaction().stack_role() == StackRole::WalkMagic) update_units_at(room, tiles);
    update_item(room, item);
    update_tiles(room, tiles);  // Arcturus's updateTiles, then UpdateStackHeight once more
    update_tiles(room, tiles);
    send_room(room, StackHelperTileHeightComposer{item.id, int32_t(height * 100)});
    return true;
}

}  // namespace hotel::items
