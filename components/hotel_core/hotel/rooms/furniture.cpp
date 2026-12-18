#include "hotel/users/composers.hpp"
#include "hotel/rooms/furniture.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hotel/common/java.hpp"
#include "hotel/common/text.hpp"
#include "hotel/events.hpp"
#include "hotel/users/furniture.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "furniture";

constexpr std::string_view PLACEMENT_ERROR = "furni_placement_error";  // Arcturus's BubbleAlertKeys.FURNITURE_PLACEMENT_ERROR

using namespace furni_error;
using items::StackRole;
using java::parse_int;

// Arcturus's serializeFloorData.
void write_floor_data(Writer& w, const RoomItem& item) {
    const items::ItemDefinition& d = *item.definition;
    w.i32(item.id).i32(d.sprite_id()).i32(item.x).i32(item.y).i32(item.rotation).str(java::double_string(item.z));
    if (item.interaction().fixed_height_text() || text::iequals(d.name(), "gnome_box"))
        w.str("1.0");
    else if (d.allow_walk() || d.allow_sit())  // the latter only for an item in a room: always, here
        w.str(java::double_string(item_height(item)));
    else
        w.str("");
}

// Arcturus's serializeExtradata: the interaction's data, then a limited item's numbers.
void write_extradata(Writer& w, const RoomItem& item) {
    item.interaction().write_data(w, item.extradata, item.limited() ? 256 : 0);
    if (item.limited()) w.i32(item.limited_number).i32(item.limited_stack);
}

// Whether things stack at the item's own height on its tiles (stack helpers and magic tiles).
bool helps_stack(const RoomItem& item) { return item.interaction().stack_role() != StackRole::None; }

void write_floor_item(Writer& w, const RoomItem& item, bool update) {
    write_floor_data(w, item);
    w.i32(item.interaction().floor_extra(item.extradata, update));
    write_extradata(w, item);
    w.i32(-1).i32(update ? 0 : item.interaction().floor_usage(item)).i32(item.owner_id);
}

// Arcturus's serializeWallData.
void write_wall_item(Writer& w, const RoomItem& item) {
    w.str(std::to_string(item.id)).i32(item.definition->sprite_id()).str(item.wall_position);
    w.str(item.interaction().wall_data(item));
    w.i32(-1).i32(item.interaction().usable(item) ? 1 : 0).i32(item.owner_id);
}

// Arcturus's furniOwnerNames: everyone with furniture in the room, by id.
void write_owners(Writer& w, const Room& room, const UserStore& users) {
    std::vector<int32_t> owners;
    for (const RoomItem& item : room.items)
        if (item.definition && std::ranges::find(owners, item.owner_id) == owners.end()) owners.push_back(item.owner_id);
    for (const int32_t id : room.pet_owners_shown)  // the owners of the pets it loaded with, as Arcturus adds them too
        if (std::ranges::find(owners, id) == owners.end()) owners.push_back(id);
    std::vector<std::pair<int32_t, std::string_view>> named;
    for (const int32_t id : owners)
        if (const User* u = users.find_by_id(id)) named.emplace_back(id, u->username());
    w.i32(int32_t(named.size()));
    for (const auto& [id, name] : named) w.i32(id).str(name);
}

class FloorItemComposer : public Composer {
public:
    FloorItemComposer(uint16_t header, const RoomItem& item, std::string_view owner_name = {}, bool update = false)
        : Composer(header), item_(item), owner_name_(owner_name), update_(update), added_(header == packets::out::FLOOR_ITEM_ADD) {}
protected:
    void body(Writer& w) const override {
        write_floor_item(w, item_, update_);
        if (added_) w.str(owner_name_);
    }
private:
    const RoomItem& item_;
    std::string_view owner_name_;
    bool update_;
    bool added_;  // AddFloorItem: with the owner's name
};

// AddFloorItem: the item and its owner's name.
FloorItemComposer floor_added(const RoomItem& item, std::string_view owner) { return {packets::out::FLOOR_ITEM_ADD, item, owner}; }
// FloorItemUpdate.
FloorItemComposer floor_updated(const RoomItem& item) { return {packets::out::FLOOR_ITEM_UPDATE, item, {}, true}; }

class WallItemComposer : public Composer {
public:
    WallItemComposer(uint16_t header, const RoomItem& item, std::optional<std::string> after)
        : Composer(header), item_(item), after_(std::move(after)) {}
protected:
    void body(Writer& w) const override {
        write_wall_item(w, item_);
        if (after_) w.str(*after_);
    }
private:
    const RoomItem& item_;
    std::optional<std::string> after_;  // the owner's name when added
};

// [int32 id][int32 state]: Arcturus's ItemStateComposer, the state as a number (0 when it is not one).
class ItemStateComposer : public Composer {
public:
    explicit ItemStateComposer(const RoomItem& item) : Composer(packets::out::ITEM_STATE), item_(item) {}
protected:
    void body(Writer& w) const override {
        int32_t state = 0;
        if (!parse_int(item_.extradata, state)) state = 0;
        w.i32(item_.id).i32(state);
    }
private:
    const RoomItem& item_;
};

std::vector<std::string_view> split_spaces(std::string_view s) {
    std::vector<std::string_view> out;
    size_t at = 0;
    while (at <= s.size()) {
        const size_t sp = s.find(' ', at);
        out.push_back(s.substr(at, sp == std::string_view::npos ? std::string_view::npos : sp - at));
        if (sp == std::string_view::npos) break;
        at = sp + 1;
    }
    while (!out.empty() && out.back().empty()) out.pop_back();  // Java's split drops trailing empty strings
    return out;
}

bool tile_valid(const Room& room, int32_t x, int32_t y) { return on_map(room, x, y) && is_tile(*room.model_data, x, y); }

bool unit_at(const Room& room, int32_t x, int32_t y) {
    return std::ranges::any_of(room.units, [&](const RoomUnit& u) { return u.x == x && u.y == y; });
}

Tiles tiles_of(const ItemRect& r) {
    Tiles out;
    for (int32_t y = r.y; y < r.y + r.length; y++)
        for (int32_t x = r.x; x < r.x + r.width; x++) out.emplace_back(x, y);
    return out;
}

}  // namespace

// A room not loaded has no map, and no tile is on it: deleting one picks its furniture up all the same (hotel_fuzz).
bool on_map(const Room& room, int32_t x, int32_t y) {
    if (!room.model_data) return false;
    const RoomModel& m = *room.model_data;
    return x >= 0 && y >= 0 && x < m.width() && y < m.height();
}

namespace {

// The room's tile index, found again when stale or for another map: each floor item's tiles on the map, in the list's order.
const RoomItems::TileIndex& tile_index(const Room& room) {
    RoomItems::TileIndex& t = room.items.tile_index();
    const RoomModel& m = *room.model_data;
    if (!t.stale && t.model == &m) return t;
    t.model = &m;
    t.width = m.width();
    t.height = m.height();
    t.start.assign(size_t(t.width) * size_t(t.height) + 1, 0);
    // Each item's tiles on the map, as a rectangle: counted, then filled in, item by item, so each tile's are in the list's order.
    const auto each_tile = [&t](const RoomItem& item, auto f) {
        const ItemRect r = item_rect(item);
        for (int32_t y = std::max<int32_t>(r.y, 0); y < std::min<int32_t>(r.y + r.length, t.height); y++)
            for (int32_t x = std::max<int32_t>(r.x, 0); x < std::min<int32_t>(r.x + r.width, t.width); x++) f(size_t(y) * size_t(t.width) + size_t(x));
    };
    for (const RoomItem& item : room.items)
        if (item.on_floor()) each_tile(item, [&t](size_t tile) { t.start[tile + 1]++; });
    for (size_t i = 1; i < t.start.size(); i++) t.start[i] += t.start[i - 1];
    t.at.assign(t.start.back(), 0);
    std::vector<uint32_t> next(t.start.begin(), t.start.end() - 1);
    for (uint32_t i = 0; i < room.items.size(); i++)
        if (room.items[i].on_floor()) each_tile(room.items[i], [&](size_t tile) { t.at[next[tile]++] = i; });
    t.stale = false;
    return t;
}

// f(item) for each floor item over the tile, in the list's order, until f says to stop (true): whether it did. On the map, only those
// the tile index has; off it (or with no map), every floor item is looked at.
template <class F>
bool each_on_tile(const Room& room, int32_t x, int32_t y, F f) {
    if (on_map(room, x, y)) {
        const RoomItems::TileIndex& t = tile_index(room);
        const size_t tile = size_t(y) * size_t(t.width) + size_t(x);
        for (uint32_t i = t.start[tile]; i < t.start[tile + 1]; i++)
            if (f(room.items[t.at[i]])) return true;
        return false;
    }
    for (const RoomItem& item : room.items)
        if (item.on_floor() && item_rect(item).covers(x, y) && f(item)) return true;
    return false;
}

}  // namespace

bool tile_index_holds(const Room& room) {
    if (!room.model_data) return true;
    const RoomModel& m = *room.model_data;
    for (int32_t y = 0; y < m.height(); y++)
        for (int32_t x = 0; x < m.width(); x++) {
            std::vector<const RoomItem*> indexed, walked;
            each_on_tile(room, x, y, [&indexed](const RoomItem& item) { return indexed.push_back(&item), false; });
            for (const RoomItem& item : room.items)
                if (item.on_floor() && item_rect(item).covers(x, y)) walked.push_back(&item);
            if (indexed != walked) return false;
        }
    return true;
}

// The tiles that are on the map, as Arcturus's getTilesAt gives them.
Tiles map_tiles_of(const Room& room, const ItemRect& r) {
    Tiles out;
    for (const auto& [x, y] : tiles_of(r))
        if (on_map(room, x, y)) out.emplace_back(x, y);
    return out;
}

// Arcturus's updateTiles: UpdateStackHeight for the tiles, to the room.
void update_tiles(Room& room, const Tiles& tiles) {
    if (tiles.empty()) return;
    for (size_t at = 0; at < tiles.size(); at += 127) {
        const size_t n = std::min<size_t>(127, tiles.size() - at);
        send_room(room, UpdateStackHeightComposer{room, std::span(tiles.data() + at, n)});
    }
}

void bubble(User& u, std::string_view error) { send_to(u, BubbleAlertComposer{PLACEMENT_ERROR, error}); }

namespace {

// The item into the room's list; nullptr, logged, when one with its id is there already (ids are the hotel's, so never).
RoomItem* added_to(Room& room, RoomItem item) {
    const int32_t id = item.id;
    RoomItem* added = room.items.push_back(std::move(item));
    if (!added) LOGW(TAG, "item %ld is in room %ld already: not added again", long(id), long(room.id));
    return added;
}

}  // namespace

namespace {

// Whether the user may place or move floor furniture in the room (Arcturus's canPlaceFurnitureAt, its rights part).
bool may_arrange(const Room& room, const User& u) { return has_rights(room, u) || u.rank().move_rotate == Access::Yes; }

// The highest item over all the tiles (Arcturus's getTopItemAt(tiles, exclude)).
const RoomItem* top_item_over(const Room& room, const Tiles& tiles, const RoomItem* exclude) {
    const RoomItem* top = nullptr;
    for (const auto& [x, y] : tiles) {
        const RoomItem* t = top_item_at(room, x, y, exclude);
        if (t && (!top || t->z + item_height(*t) >= top->z + item_height(*top))) top = t;
    }
    return top;
}

const RoomItem* stack_helper_at(const Room& room, int32_t x, int32_t y, const RoomItem* exclude) {
    const RoomItem* helper = nullptr;
    each_on_tile(room, x, y, [&](const RoomItem& item) { return &item != exclude && helps_stack(item) && (helper = &item); });
    return helper;
}

// Arcturus's furnitureFitsAt(tile, item, rotation, true): the error, or empty.
std::string_view fits_at(const Room& room, const RoomItem& item, int32_t x, int32_t y, int32_t rotation) {
    const ItemRect r = item_rect(item, x, y, rotation);
    for (const auto& [tx, ty] : tiles_of(r))
        if (!tile_valid(room, tx, ty)) return CANT_SET;
    if (helps_stack(item)) return {};
    for (const auto& [tx, ty] : tiles_of(r))
        if (unit_at(room, tx, ty)) return CANT_SET;
    for (const auto& [tx, ty] : tiles_of(r)) {
        const RoomItem* top = top_item_at(room, tx, ty, &item);
        if (top && !top->definition->allow_stack()) return CANT_SET;
    }
    return {};
}

// Takes the user's inventory item and places it, its definition there (RoomPlaceItemEvent past its parsing).
void place_floor(Hotel& h, User& u, Room& room, const inventory::Item& from, const items::Definition& def, int32_t x, int32_t y,
                 int32_t rotation) {
    RoomItem item{.id = from.id, .owner_id = u.id, .definition_id = from.definition_id, .definition = def, .x = x, .y = y,
                  .rotation = rotation, .extradata = from.extradata, .limited_number = from.limited_number,
                  .limited_stack = from.limited_stack};
    // Arcturus's canPlaceFurnitureAt: the tile is on the map (checked by the caller), then the limit, a real tile, and rights.
    if (room.items.size() >= core::MAX_ROOM_ITEMS) return bubble(u, MAX_ITEMS);
    if (!tile_valid(room, x, y)) return bubble(u, CANT_SET);
    if (!may_arrange(room, u)) return bubble(u, NO_RIGHTS);
    if (const std::string_view error = fits_at(room, item, x, y, rotation); !error.empty()) return bubble(u, error);
    // The highest stack over its tiles (each tile's stored height: where nothing stacks, the floor's).
    const Tiles tiles = map_tiles_of(room, item_rect(item));
    double z = -1;
    for (const auto& [tx, ty] : tiles) {
        const double s = stack_height(room, tx, ty);
        z = std::max(z, s >= 0 ? s : double(room.model_data->tile_height(tx, ty)));
    }
    item.z = z;
    const int32_t id = item.id, shown_id = from.from_gift ? -from.id : from.id;  // getGiftAdjustedId
    RoomItem* placed = added_to(room, std::move(item));
    if (!placed) return;
    h.rooms.changed(room);
    h.rooms.events.publish(h, FurniturePlaced{room, u, *placed});
    update_tiles(room, tiles);
    if (const RoomItem* shown = room.items.find(id)) send_room(room, floor_added(*shown, u.username()));
    h.rooms.events.publish(h, FurnitureShown{room});
    send_to(u, InventoryItemRemovedComposer{shown_id});
    u.inventory.items.remove(id);
}

void place_wall(Hotel& h, User& u, Room& room, const inventory::Item& from, const items::Definition& def, std::string position) {
    if (!has_rights(room, u)) return bubble(u, NO_RIGHTS);
    if (room.items.size() >= core::MAX_ROOM_ITEMS) return bubble(u, MAX_ITEMS);  // not in Arcturus, which has no limit for these
    RoomItem item{.id = from.id, .owner_id = u.id, .definition_id = from.definition_id, .definition = def,
                  .wall_position = std::move(position), .extradata = from.extradata, .limited_number = from.limited_number,
                  .limited_stack = from.limited_stack};
    const int32_t id = item.id, shown_id = from.from_gift ? -from.id : from.id;  // getGiftAdjustedId
    RoomItem* placed = added_to(room, std::move(item));
    if (!placed) return;
    h.rooms.changed(room);
    send_room(room, WallItemComposer{packets::out::WALL_ITEM_ADD, *placed, std::string(u.username())});
    h.rooms.events.publish(h, FurniturePlaced{room, u, *placed});
    send_to(u, InventoryItemRemovedComposer{shown_id});
    u.inventory.items.remove(id);
}

// The rest of RoomPlaceItemEvent once the item's definition is there.
void place(Hotel& h, UserRef ref, int32_t item_id, const std::vector<std::string>& values, const items::Definition& def) {
    User* u = h.users.find(ref);
    if (!u || !u->room || !u->room->model_data) return;
    Room& room = *u->room;
    const inventory::Item* from = u->inventory.items.find(item_id);
    if (!from || from->definition_id != def->id()) return;
    if (def->type() == items::FurnitureType::Wall) {
        if (values.size() < 4) return;
        std::string position = values[1] + " " + values[2] + " " + values[3];
        if (position.size() > MAX_WALL_POSITION) return;
        return place_wall(h, *u, room, *from, def, std::move(position));
    }
    int32_t x = 0, y = 0, rotation = 0;
    if (values.size() < 4 || !parse_int(values[1], x) || !parse_int(values[2], y) || !parse_int(values[3], rotation)) return;
    if (x < INT16_MIN || x > INT16_MAX || y < INT16_MIN || y > INT16_MAX) return;  // Java's parseShort
    if (!on_map(room, x, y)) return;  // Arcturus reports a scripter
    place_floor(h, *u, room, *from, def, x, y, rotation);
}

}  // namespace

// Arcturus's pickUpItem: out of the room, into its owner's inventory (whose client, when online, is told).
void pick_up(Hotel& h, Room& room, int32_t item_id, bool over_limit) {
    RoomItem* it = room.items.find(item_id);
    if (!it) return;
    User* owner = h.users.find_by_id(it->owner_id);
    if (owner && owner->inventory.items.full() && !over_limit) {
        LOGW(TAG, "item %ld: user %ld's inventory is full, left in room %ld", long(it->id), long(owner->id), long(room.id));
        return;
    }
    h.rooms.events.publish(h, FurniturePickingUp{room, *it});
    const RoomItem item = std::move(*it);
    room.items.erase(item_id);
    h.rooms.changed(room);
    if (item.on_floor()) {
        send_room(room, FloorItemRemovedComposer{item});
        const Tiles tiles = map_tiles_of(room, item_rect(item));
        update_tiles(room, tiles);  // Arcturus sends these twice: once itself, once in updateTiles
        update_tiles(room, tiles);
        update_units_at(room, tiles);
    } else {
        send_room(room, WallItemRemovedComposer{item});
    }
    if (!owner) return;  // its owner is gone: so is the item
    owner->inventory.items.receive({item.id, item.definition_id, item.extradata, item.limited_number, item.limited_stack}, over_limit);
    const int32_t ids[] = {item.id};
    notify_new_items(*owner, ids);
}

// Arcturus's updateItemState: the state to the room (the whole item when limited), and a floor item's tiles.
void update_item_state(Room& room, const RoomItem& item) {
    if (!item.limited()) send_room(room, ItemStateComposer{item});
    else send_room(room, floor_updated(item));
    if (item.on_floor()) update_tiles(room, map_tiles_of(room, item_rect(item)));
}

void send_item_state(Room& room, const RoomItem& item) { send_room(room, ItemStateComposer{item}); }

// Arcturus's updateItem: the item to the room, and a floor item's tiles.
void update_item(Room& room, const RoomItem& item) {
    if (item.on_floor()) {
        send_room(room, floor_updated(item));
        update_tiles(room, map_tiles_of(room, item_rect(item)));
    } else if (item.on_wall()) {
        // Arcturus also appends the owner's id as a string, which Nitro never reads: left out.
        send_room(room, WallItemComposer{packets::out::WALL_ITEM_UPDATE, item, std::nullopt});
    }
}

// Arcturus's tilesAdjecent: the unit stands on or next to the item's tile.
bool next_to(const RoomItem& item, const RoomUnit& unit) { return std::abs(item.x - unit.x) <= 1 && std::abs(item.y - unit.y) <= 1; }

ItemInRoom item_in_room(User& u, int32_t item_id) {
    ItemInRoom out;
    if (!u.room || !u.room->model_data) return out;
    out.room = u.room;
    out.unit = u.room->unit_of(u);
    RoomItem* item = find_item(*u.room, item_id);
    if (item && item->definition) out.item = item;
    return out;
}

ItemRect item_rect(const RoomItem& item, int32_t x, int32_t y, int32_t rotation) {
    const int32_t w = item.definition ? item.definition->width() : 1, l = item.definition ? item.definition->length() : 1;
    const int32_t r = rotation % 8;
    if (r == 2 || r == 6) return {x, y, l, w};
    return {x, y, w, l};
}

RoomItem* find_item(Room& room, int32_t id) { return room.items.find(id); }

const RoomItem* top_item_at(const Room& room, int32_t x, int32_t y, const RoomItem* exclude) {
    const RoomItem* top = nullptr;
    each_on_tile(room, x, y, [&](const RoomItem& item) {
        if (&item != exclude && !(top && top->z + item_height(*top) > item.z + item_height(item))) top = &item;
        return false;
    });
    return top;
}

double stack_height(const Room& room, int32_t x, int32_t y, const RoomItem* exclude) {
    if (x < 0 || y < 0 || !room.model_data) return 0;
    if (const RoomItem* helper = stack_helper_at(room, x, y, exclude)) return helper->z;
    double height = on_map(room, x, y) ? std::max<int32_t>(0, height_at(*room.model_data, x, y)) : 0;
    bool can_stack = true;
    if (const RoomItem* top = top_item_at(room, x, y, exclude)) {
        can_stack = top->definition->allow_stack();
        height = top->z + (top->definition->allow_sit() ? 0 : item_height(*top));
    }
    return can_stack ? height : -1;
}

TileState tile_state(const Room& room, int32_t x, int32_t y, const RoomItem* exclude) {
    if (!room.model_data || !tile_valid(room, x, y)) return TileState::Invalid;
    TileState result = TileState::Open;
    const RoomItem* tallest = nullptr;
    const bool lay = each_on_tile(room, x, y, [&](const RoomItem& item) {
        if (&item == exclude) return false;
        const items::ItemDefinition& d = *item.definition;
        if (d.allow_lay()) return true;
        if (tallest && tallest->z + item_height(*tallest) > item.z + item_height(item)) return false;
        result = item_walkable(item) ? TileState::Open : TileState::Blocked;
        if (d.allow_sit()) result = TileState::Sit;
        tallest = &item;
        return false;
    });
    return lay ? TileState::Lay : result;
}

double tile_stack_height(const Room& room, int32_t x, int32_t y) {
    const double s = stack_height(room, x, y);
    return s >= 0 ? s : double(height_at(*room.model_data, x, y));
}

const RoomItem* magic_tile_at(const Room& room, int32_t x, int32_t y) {
    const RoomItem* magic = nullptr;
    each_on_tile(room, x, y, [&](const RoomItem& item) { return item.interaction().stack_role() == StackRole::WalkMagic && (magic = &item); });
    return magic;
}

const RoomItem* tallest_chair_at(const Room& room, int32_t x, int32_t y) {
    const RoomItem* tallest = nullptr;
    each_on_tile(room, x, y, [&](const RoomItem& item) {
        if (item.definition->allow_sit() && !(tallest && tallest->z + item_height(*tallest) > item.z + item_height(item))) tallest = &item;
        return false;
    });
    return tallest;
}

void update_units_at(Room& room, std::span<const std::pair<int32_t, int32_t>> tiles) {
    for (const auto& [x, y] : tiles) {
        const RoomItem* top = top_item_at(room, x, y);
        for (RoomUnit& unit : room.units) {
            if (unit.x != x || unit.y != y) continue;
            const double old_z = unit.z;
            const int32_t old_rotation = unit.body_rotation;
            bool updated = false;
            if (unit.furni_sit && (!top || !top->definition->allow_sit())) {
                unit.furni_sit.reset();
                updated = true;
            }
            if (unit.furni_lay && (!top || !top->definition->allow_lay())) {
                unit.furni_lay.reset();
                updated = true;
            }
            if (top && (top->definition->allow_sit() || top->definition->allow_lay())) {
                unit.z = unit.prev_z = top->z;
                unit.head_rotation = unit.body_rotation = top->rotation % 8;
            } else {
                unit.z = unit.prev_z = tile_stack_height(room, x, y);
            }
            if (unit.z != old_z || updated || unit.body_rotation != old_rotation) unit.status_changed = true;
        }
    }
}

bool settle_unit(Room& room, RoomUnit& unit) {
    bool changed = false;
    if (!unit.sitting) {  // sitting down by command keeps one sitting wherever
        const RoomItem* chair = tallest_chair_at(room, unit.x, unit.y);
        if (!chair) {
            if (unit.furni_sit) {
                unit.furni_sit.reset();
                changed = true;
            }
        } else if (tile_state(room, unit.x, unit.y) == TileState::Sit && !unit.furni_sit) {
            if (unit.dance != 0) {  // Arcturus's dance(unit, NONE)
                unit.dance = 0;
                send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_DANCE, unit.id, 0});
            }
            unit.furni_sit = item_height(*chair);
            unit.z = chair->z;
            unit.head_rotation = unit.body_rotation = chair->rotation % 8;
            return true;
        }
    }
    const RoomItem* top = top_item_at(room, unit.x, unit.y);
    if (!top || !top->definition->allow_lay()) {
        if (unit.furni_lay) {
            unit.furni_lay.reset();
            changed = true;
        }
    } else if (!unit.furni_lay) {
        unit.furni_lay = item_height(*top);
        unit.head_rotation = unit.body_rotation = top->rotation % 4;
        if (top->rotation == 0 || top->rotation == 4) unit.y = top->y;  // onto the bed's pillow row
        else unit.x = top->x;
        changed = true;
    }
    return changed;
}

int16_t relative_height(const Room& room, int32_t x, int32_t y) {
    if (!tile_valid(room, x, y)) return INT16_MAX;
    const double s = stack_height(room, x, y);
    if (s < 0 || s == INT16_MAX) return 64 * 256;
    return int16_t(s * 256.0);
}

bool load_room_items(Hotel& h, Room& room, std::function<void(Hotel&)> done) {
    std::vector<int32_t> ids;
    for (RoomItem& item : room.items) {
        if (!item.definition) item.definition = h.item_definitions.find(item.definition_id);
        if (!item.definition && std::ranges::find(ids, item.definition_id) == ids.end()) ids.push_back(item.definition_id);
    }
    room.items.moved();  // with definitions, they have tiles
    if (ids.empty()) {
        done(h);
        return true;
    }
    const int32_t room_id = room.id;
    return h.item_definitions.fetch(ids, [&h, room_id, ids, done = std::move(done)](bool ok, std::vector<items::Definition>& definitions) {
        if (!ok) LOGW(TAG, "Redis unavailable: room %ld's furniture without its definitions", long(room_id));
        if (Room* r = h.rooms.find(room_id))
            for (RoomItem& item : r->items) {
                if (item.definition) continue;
                const auto at = std::ranges::find(ids, item.definition_id);
                if (at != ids.end()) item.definition = definitions[size_t(at - ids.begin())];
                else item.definition = h.item_definitions.find(item.definition_id);
            }
        if (Room* r = h.rooms.find(room_id)) r->items.moved();
        done(h);
    });
}

void unload_room_items(Hotel& h, Room& room) {
    h.rooms.events.publish(h, RoomItemsUnloading{room});
    for (RoomItem& item : room.items) {
        item.ticks = 0;
        item.definition.reset();
    }
    room.items.moved();
}

namespace {
bool (*wired_box)(const RoomItem&) = nullptr;
}  // namespace

void set_wired_boxes(bool (*is_wired_box)(const RoomItem& item)) { wired_box = is_wired_box; }

RoomFloorItemsComposer::RoomFloorItemsComposer(const Room& room, const UserStore& users, Choice choose)
    : Composer(packets::out::ROOM_FLOOR_ITEMS), room_(room), users_(users), choose_(std::move(choose)) {}

bool RoomFloorItemsComposer::shown(const RoomItem& item) const {
    if (!item.on_floor()) return false;
    if (choose_) return choose_(item);
    return !room_.hide_wired || !wired_box || !wired_box(item);  // Arcturus's RoomManager leaves hidden wired out
}

void RoomFloorItemsComposer::body(Writer& w) const {
    write_owners(w, room_, users_);
    w.i32(int32_t(std::ranges::count_if(room_.items, [this](const RoomItem& item) { return shown(item); })));
    for (const RoomItem& item : room_.items)
        if (shown(item)) write_floor_item(w, item, false);
}

RoomWallItemsComposer::RoomWallItemsComposer(const Room& room, const UserStore& users)
    : Composer(packets::out::ROOM_WALL_ITEMS), room_(room), users_(users) {}

void RoomWallItemsComposer::body(Writer& w) const {
    write_owners(w, room_, users_);
    w.i32(int32_t(std::ranges::count_if(room_.items, &RoomItem::on_wall)));
    for (const RoomItem& item : room_.items)
        if (item.on_wall()) write_wall_item(w, item);
}

RoomRelativeMapComposer::RoomRelativeMapComposer(const Room& room) : Composer(packets::out::ROOM_RELATIVE_MAP), room_(room) {}

void RoomRelativeMapComposer::body(Writer& w) const {
    const RoomModel& m = *room_.model_data;
    w.i32(m.width()).i32(m.width() * m.height());
    for (int32_t y = 0; y < m.height(); y++)
        for (int32_t x = 0; x < m.width(); x++) w.i16(relative_height(room_, x, y));
}

UpdateStackHeightComposer::UpdateStackHeightComposer(const Room& room, std::span<const std::pair<int32_t, int32_t>> tiles)
    : Composer(packets::out::UPDATE_STACK_HEIGHT), room_(room), tiles_(tiles) {}

void UpdateStackHeightComposer::body(Writer& w) const {
    w.i8(int8_t(tiles_.size()));
    for (const auto& [x, y] : tiles_) w.i8(int8_t(x)).i8(int8_t(y)).i16(relative_height(room_, x, y));
}


bool on_place_item(Hotel& h, Connection& c, Reader& r) {
    const std::string_view text = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    const std::vector<std::string_view> parts = split_spaces(text);
    int32_t item_id = -1;
    if (!parts.empty() && !parse_int(parts[0], item_id)) return true;  // Arcturus's parseInt throws
    if (!u.room || !u.room->unit_of(u)) return bubble(u, NO_RIGHTS), true;
    const inventory::Item* item = u.inventory.items.find(item_id);
    if (!item) return true;
    std::vector<std::string> values(parts.begin(), parts.end());
    const UserRef ref = u.ref();
    const int32_t definition_id = item->definition_id;
    auto then = [&h, ref, item_id, values](const items::Definition& def) {
        if (!def->interaction_traits().placeable()) return;  // they go up another way
        place(h, ref, item_id, values, def);
    };
    if (const items::Definition def = h.item_definitions.find(definition_id)) {
        then(def);
        return true;
    }
    const bool queued = h.item_definitions.fetch({definition_id}, [then](bool, std::vector<items::Definition>& defs) {
        if (!defs.empty() && defs[0]) then(defs[0]);
    });
    if (!queued) LOGW(TAG, "Redis queue full: user %ld's item %ld not placed", long(u.id), long(item_id));
    return true;
}

bool on_move_floor_item(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32(), x = r.i32(), y = r.i32(), rotation = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    ItemInRoom at = item_in_room(u, id);
    if (!at.item || !at.item->on_floor()) return true;
    Room& room = *at.room;
    RoomItem& item = *at.item;
    auto refuse = [&](std::string_view error) {
        bubble(u, error);
        send_to(u, floor_updated(item));
        return true;
    };
    // canPlaceFurnitureAt
    if (room.items.size() >= core::MAX_ROOM_ITEMS + 1) return refuse(MAX_ITEMS);  // Arcturus counts the item itself; never here
    if (!tile_valid(room, x, y)) return refuse(CANT_SET);
    if (!may_arrange(room, u)) return refuse(NO_RIGHTS);
    // moveFurniTo
    const bool magic = helps_stack(item);
    const RoomItem* helper = stack_helper_at(room, x, y, &item);
    const Tiles tiles = tiles_of(item_rect(item, x, y, rotation));
    const RoomItem* top = top_item_over(room, tiles, nullptr);
    if (!helper && (x != item.x || y != item.y)) {
        for (const auto& [tx, ty] : tiles) {
            const RoomItem* tile_top = top_item_at(room, tx, ty);
            const bool blocked = tile_top && tile_top != &item
                                     ? !tile_valid(room, tx, ty) || !tile_top->definition->allow_stack()
                                     : tile_state(room, tx, ty, &item) == TileState::Invalid;
            if (!magic && blocked) return refuse(CANT_SET);
            if (!magic && unit_at(room, tx, ty)) return refuse(CANT_SET);
        }
    }
    if (rotation != item.rotation && top && top != &item &&
        ((!helper && !top->definition->allow_stack()) || top->z + item_height(*top) + item_height(item) > MAXIMUM_FURNI_HEIGHT))
        return refuse(CANT_SET);
    double z = 0;
    if (helper) {
        z = helper->extradata.empty() ? 0 : std::strtod(helper->extradata.c_str(), nullptr) / 100;
    } else if (top == &item) {
        z = item.z;
    } else if (magic && top) {
        z = top->z + top->definition->height();
    } else {
        z = stack_height(room, x, y, &item);
        for (const auto& [tx, ty] : tiles) z = std::max(z, stack_height(room, tx, ty, &item));
    }
    if (z > MAXIMUM_FURNI_HEIGHT || z < room.model_data->tile_height(x, y)) return refuse(CANT_SET);
    const Tiles old_tiles = map_tiles_of(room, item_rect(item));
    item.x = x;
    item.y = y;
    item.rotation = rotation;
    room.items.moved();
    item.z = magic ? double(room.model_data->tile_height(x, y)) : std::min(z, MAXIMUM_FURNI_HEIGHT);
    if (magic) item.extradata = java::double_string(item.z * 100);
    h.rooms.changed(room);
    send_room(room, floor_updated(item));
    Tiles changed = map_tiles_of(room, item_rect(item));
    for (const auto& t : old_tiles)
        if (std::ranges::find(changed, t) == changed.end()) changed.push_back(t);
    update_tiles(room, changed);
    update_units_at(room, changed);
    return true;
}

bool on_move_wall_item(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const std::string_view position = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (!u.room) return true;
    Room& room = *u.room;
    if (!has_rights(room, u) && u.rank().place_furni != Access::Yes) return bubble(u, NO_RIGHTS), true;
    if (id <= 0 || position.size() <= 13 || position.size() > MAX_WALL_POSITION) return true;
    RoomItem* item = find_item(room, id);
    if (!item || !item->definition) return true;
    item->wall_position = position;
    h.rooms.changed(room);
    update_item(room, *item);
    return true;
}

bool on_pickup_item(Hotel& h, Connection& c, Reader& r) {
    r.i32();  // 10 for floor items, 20 for wall ones: Arcturus goes by the item
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    ItemInRoom at = item_in_room(u, id);
    if (!at.item || !at.item->interaction().can_pick_up()) return true;
    Room& room = *at.room;
    RoomItem& item = *at.item;
    if (item.owner_id == u.id) {
        pick_up(h, room, id);
    } else if (has_rights(room, u)) {
        if (u.rank().any_room_owner == Access::Yes) item.owner_id = u.id;  // it becomes theirs
        else if (u.id != room.owner_id && item.owner_id == room.owner_id) return true;
        pick_up(h, room, id);
    }
    return true;
}

bool on_toggle_floor_item(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t state = r.i32();
    if (!r.ok()) return false;
    ItemInRoom at = item_in_room(*c.user, id);
    if (!at.item || !at.item->on_floor()) return true;
    h.rooms.events.publish(h, FurnitureClicked{*at.room, *c.user, *at.item, state});
    return true;
}

bool on_toggle_wall_item(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t state = r.i32();
    if (!r.ok()) return false;
    ItemInRoom at = item_in_room(*c.user, id);
    if (!at.item || text::iequals(at.item->definition->name(), "poster")) return true;
    // The click may take the item away (a listener in another module): only what is still there is sent.
    const int32_t room_id = at.room->id;
    h.rooms.events.publish(h, FurnitureClicked{*at.room, *c.user, *at.item, state});
    if (Room* room = h.rooms.find(room_id))
        if (const RoomItem* item = find_item(*room, id)) update_item(*room, *item);
    return true;
}

bool on_move_floor_item_to(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t x = r.i32(), y = r.i32();
    const double z = double(r.i32()) / 10000;
    const int32_t rotation = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    ItemInRoom at = item_in_room(u, id);
    if (!at.item || !at.item->on_floor() || !may_arrange(*at.room, u)) return true;
    Room& room = *at.room;
    RoomItem& item = *at.item;
    if (!on_map(room, x, y)) return true;
    // Arcturus's moveFurniTo with a height: it turns the item first, whether or not the move goes through.
    item.rotation = rotation;
    room.items.moved();
    if (z <= MAXIMUM_FURNI_HEIGHT && z >= height_at(*room.model_data, x, y)) {
        const Tiles old_tiles = map_tiles_of(room, item_rect(item));
        item.x = x;
        item.y = y;
        room.items.moved();
        item.z = z;
        if (item.interaction().stack_role() == StackRole::Helper) {
            item.z = height_at(*room.model_data, x, y);
            item.extradata = java::double_string(item.z * 100);
        }
        h.rooms.changed(room);
        send_room(room, floor_updated(item));
        Tiles changed = map_tiles_of(room, item_rect(item));
        for (const auto& t : old_tiles)
            if (std::ranges::find(changed, t) == changed.end()) changed.push_back(t);
        update_tiles(room, changed);
        update_units_at(room, changed);
    }
    h.rooms.changed(room);
    send_to(u, floor_updated(item));
    return true;
}

RoomItem* put_on_wall(Hotel& h, Room& room, RoomItem item, std::string_view owner_name) {
    RoomItem* added = added_to(room, std::move(item));
    if (!added) return nullptr;
    h.rooms.changed(room);
    send_room(room, WallItemComposer{packets::out::WALL_ITEM_ADD, *added, std::string(owner_name)});
    return added;
}

RoomItem* put_on_floor(Hotel& h, Room& room, RoomItem item, std::string_view owner_name) {
    RoomItem* added = added_to(room, std::move(item));
    if (!added) return nullptr;
    h.rooms.changed(room);
    send_room(room, floor_added(*added, owner_name));
    return added;
}

RoomItem take_item(Hotel& h, Room& room, int32_t id) {
    RoomItem item = std::move(*room.items.find(id));  // it is there: the caller found it
    room.items.erase(id);
    h.rooms.changed(room);
    return item;
}

}  // namespace hotel
