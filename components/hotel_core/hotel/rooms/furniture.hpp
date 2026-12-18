// Furniture in rooms, as Arcturus's Room keeps its items: placed from the inventory by those with rights, moved, turned, picked up
// and clicked; what the client is told of each (the room's floor and wall item lists, and each change); how high things stack on a
// tile (Arcturus's getStackHeight, its tile states and the relative map's heights); and units standing, sitting or lying on it.
//
// This is what any item does. What an item does by its kind is its interaction's (hotel/items/interaction.hpp for what the room
// asks of it, hotel/items/interactions/ for the rest): the room tells the hotel's events (hotel/events.hpp) when an item is clicked,
// when the room ticks or goes quiet, and when items have been shown, and the interactions use what is below to change items and tell
// the room.
//
// The room's items are saved with it (Room::items). Their definitions come from Redis while the room is in use: load_room_items
// fetches those it lacks before anyone enters, and unload_room_items lets them go when the room empties, as its model does.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hotel/hotel.hpp"
#include "hotel/items/interaction.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

class UserStore;

constexpr size_t MAX_WALL_POSITION = 64;  // longer is refused: a wall position is ":w=x,y l=x,y r"

constexpr double MAXIMUM_FURNI_HEIGHT = 40.0;  // Arcturus's Room.MAXIMUM_FURNI_HEIGHT
constexpr double MAXIMUM_STEP_HEIGHT = 1.1;    // Arcturus's RoomLayout.MAXIMUM_STEP_HEIGHT

// Placement errors, as BubbleAlert furni_placement_error's message (Arcturus's FurnitureMovementError codes).
namespace furni_error {
constexpr std::string_view NO_RIGHTS = "${room.error.cant_set_not_owner}";
constexpr std::string_view CANT_SET = "${room.error.cant_set_item}";  // INVALID_MOVE, CANT_STACK and a unit in the way
constexpr std::string_view MAX_ITEMS = "${room.error.max_furniture}";
constexpr std::string_view MAX_STICKIES = "${room.error.max_stickies}";
}  // namespace furni_error

// Arcturus's RoomTileState.
enum class TileState { Open, Blocked, Sit, Lay, Invalid };

using Tiles = std::vector<std::pair<int32_t, int32_t>>;

// The tiles a floor item covers: width by length from (x, y), turned on its side at rotation 2 and 6 (Arcturus's getRectangle).
struct ItemRect {
    int32_t x, y, width, length;
    bool covers(int32_t tx, int32_t ty) const { return tx >= x && ty >= y && tx < x + width && ty < y + length; }
};
ItemRect item_rect(const RoomItem& item, int32_t x, int32_t y, int32_t rotation);
inline ItemRect item_rect(const RoomItem& item) { return item_rect(item, item.x, item.y, item.rotation); }

// The item's height as things stack on it (Arcturus's Item.getCurrentHeight).
inline double item_height(const RoomItem& item) { return item.interaction().height(item); }
// Whether a unit can walk through it (Arcturus's isWalkable).
inline bool item_walkable(const RoomItem& item) { return item.interaction().walkable(item); }

// Whether (x, y) is inside the room's map (a tile or not).
bool on_map(const Room& room, int32_t x, int32_t y);
// For the tests: whether the room's tile index (RoomItems::TileIndex) has, for every tile on the map, the floor items a walk through
// them all finds there, in the same order.
bool tile_index_holds(const Room& room);
// The tiles of r that are on the map, as Arcturus's getTilesAt gives them.
Tiles map_tiles_of(const Room& room, const ItemRect& r);

RoomItem* find_item(Room& room, int32_t id);
// The highest floor item on the tile, but exclude (Arcturus's getTopItemAt): highest by its top, the later on a tie.
const RoomItem* top_item_at(const Room& room, int32_t x, int32_t y, const RoomItem* exclude = nullptr);
// What stands on the tile: Arcturus's getStackHeight(x, y, false, exclude), -1 when its top item cannot be stacked on.
double stack_height(const Room& room, int32_t x, int32_t y, const RoomItem* exclude = nullptr);
// Arcturus's calculateTileState: Invalid off the model; otherwise by the items there.
TileState tile_state(const Room& room, int32_t x, int32_t y, const RoomItem* exclude = nullptr);
// What a unit standing on the tile stands at (Arcturus's RoomTile.getStackHeight): the stack height, or the floor's (the door's for
// the door) where nothing can be stacked.
double tile_stack_height(const Room& room, int32_t x, int32_t y);
// The chair with the highest seat on the tile (Arcturus's getTallestChair), or nullptr.
const RoomItem* tallest_chair_at(const Room& room, int32_t x, int32_t y);
// An item on the tile whose height units walk at (StackRole::WalkMagic), or nullptr.
const RoomItem* magic_tile_at(const Room& room, int32_t x, int32_t y);
// Units on the tiles stand, sit or lie on what is there now (Arcturus's updateHabbosAt): their height, and their rotation on a chair
// or bed; those that changed show it on the next tick.
void update_units_at(Room& room, std::span<const std::pair<int32_t, int32_t>> tiles);
// A unit that has stopped sits on the chair, or lies on the bed, under it; or stands up when there is none (Arcturus's
// cycleRoomUnit). True when its status changed.
bool settle_unit(Room& room, RoomUnit& unit);

// The tile's height in the relative map and UpdateStackHeight, as Arcturus's RoomTile.relativeHeight: 32767 off the model, the
// stack height * 256 where things can be stacked, 64 * 256 where they cannot.
int16_t relative_height(const Room& room, int32_t x, int32_t y);

// ---- for the interactions: finding items, changing them, telling the room ----

// The user's room, their unit in it and the room's item with this id, all there; the item has its definition.
struct ItemInRoom {
    Room* room = nullptr;
    RoomUnit* unit = nullptr;
    RoomItem* item = nullptr;
};
ItemInRoom item_in_room(User& u, int32_t item_id);
// Arcturus's tilesAdjecent: the unit stands on or next to the item's tile.
bool next_to(const RoomItem& item, const RoomUnit& unit);

// Arcturus's updateTiles: UpdateStackHeight for the tiles, to the room.
void update_tiles(Room& room, const Tiles& tiles);
// Arcturus's updateItem: the item to the room, and a floor item's tiles.
void update_item(Room& room, const RoomItem& item);
// Arcturus's updateItemState: the state to the room (the whole item when limited), and a floor item's tiles.
void update_item_state(Room& room, const RoomItem& item);
// ItemStateComposer alone: the item's state to the room, nothing else (Arcturus's wired boxes lighting up).
void send_item_state(Room& room, const RoomItem& item);
// A new wall item into the room, shown to everyone with its owner's name; the room's item is returned, or nullptr (nothing done)
// when one with its id is there already.
RoomItem* put_on_wall(Hotel& h, Room& room, RoomItem item, std::string_view owner_name);
// A new floor item into the room where it says, shown to everyone with its owner's name (Arcturus's addHabboItem and
// AddFloorItemComposer); the tiles are not updated. The room's item is returned, or nullptr as put_on_wall.
RoomItem* put_on_floor(Hotel& h, Room& room, RoomItem item, std::string_view owner_name);
// The item out of the room, for good, nobody told; it must be there.
RoomItem take_item(Hotel& h, Room& room, int32_t id);
// Arcturus's pickUpItem: out of the room, into its owner's inventory (whose client, when online, is told). When that is full, the item
// stays, unless over_limit: then it goes in past the limit (for a room that is going, which would take the item with it).
void pick_up(Hotel& h, Room& room, int32_t item_id, bool over_limit = false);
// BubbleAlert furni_placement_error with the error.
void bubble(User& u, std::string_view error);

// The room's items get their definitions, from the cache or Redis, then done runs (on the game thread; before this returns when
// nothing is missing). Items with no definition stay in the room, unseen and untouched, as Arcturus leaves out their rows. done is
// not called when the Redis queue is full; the room may be gone by the time it is, so it is passed only the hotel.
bool load_room_items(Hotel& h, Room& room, std::function<void(Hotel&)> done);
// The room's items let their definitions go (the room is empty), after RoomItemsUnloading.
void unload_room_items(Hotel& h, Room& room);

// Which floor items a room that hides its wired (Room::hide_wired) leaves out of its lists: the wired module's boxes, which it tells
// at start-up (listen_wired), as it alone knows them. Until then, none. The same for every hotel: a table of furniture types.
void set_wired_boxes(bool (*is_wired_box)(const RoomItem& item));

// [int32 owners]([int32 id][str name])*[int32 n](floor item)*: Arcturus's RoomFloorItemsComposer. The room's floor items, but its
// wired while the room hides them (set_wired_boxes); or those of them chosen.
class RoomFloorItemsComposer : public Composer {
public:
    using Choice = std::function<bool(const RoomItem&)>;
    RoomFloorItemsComposer(const Room& room, const UserStore& users, Choice choose = {});
protected:
    void body(Writer& w) const override;
private:
    bool shown(const RoomItem& item) const;
    const Room& room_;
    const UserStore& users_;
    Choice choose_;
};

// [int32 owners]([int32 id][str name])*[int32 n](wall item)*: Arcturus's RoomWallItemsComposer.
class RoomWallItemsComposer : public Composer {
public:
    RoomWallItemsComposer(const Room& room, const UserStore& users);
protected:
    void body(Writer& w) const override;
private:
    const Room& room_;
    const UserStore& users_;
};

// The room's relative map, with what stands on each tile (Arcturus's RoomRelativeMapComposer): [int32 width][int32 tiles]
// [int16 height]* by rows.
class RoomRelativeMapComposer : public Composer {
public:
    explicit RoomRelativeMapComposer(const Room& room);
protected:
    void body(Writer& w) const override;
private:
    const Room& room_;
};

// [int8 n]([int8 x][int8 y][int16 height])*: Arcturus's UpdateStackHeightComposer, at most 127 tiles a packet.
class UpdateStackHeightComposer : public Composer {
public:
    UpdateStackHeightComposer(const Room& room, std::span<const std::pair<int32_t, int32_t>> tiles);
protected:
    void body(Writer& w) const override;
private:
    const Room& room_;
    std::span<const std::pair<int32_t, int32_t>> tiles_;
};

// [str id][bool false][int32 owner, or 0][int32 0]: Arcturus's RemoveFloorItemComposer.
class FloorItemRemovedComposer : public Composer {
public:
    explicit FloorItemRemovedComposer(const RoomItem& item, bool no_owner = false)
        : Composer(packets::out::FLOOR_ITEM_REMOVE), item_(item), no_owner_(no_owner) {}
protected:
    void body(Writer& w) const override { w.str(std::to_string(item_.id)).boolean(false).i32(no_owner_ ? 0 : item_.owner_id).i32(0); }
private:
    const RoomItem& item_;
    bool no_owner_;
};

// [str id][int32 owner]: Arcturus's RemoveWallItemComposer.
class WallItemRemovedComposer : public Composer {
public:
    explicit WallItemRemovedComposer(const RoomItem& item) : Composer(packets::out::WALL_ITEM_REMOVE), item_(item) {}
protected:
    void body(Writer& w) const override { w.str(std::to_string(item_.id)).i32(item_.owner_id); }
private:
    const RoomItem& item_;
};

// [int32 id]: an item gone from the inventory, as Arcturus's RemoveHabboItemComposer.
class InventoryItemRemovedComposer : public Composer {
public:
    explicit InventoryItemRemovedComposer(int32_t id) : Composer(packets::out::INVENTORY_ITEM_REMOVED), id_(id) {}
protected:
    void body(Writer& w) const override { w.i32(id_); }
private:
    int32_t id_;
};

// [str "id x y rotation"] for a floor item, [str "id :w=x,y l=x,y r"] for a wall one.
bool on_place_item(Hotel& h, Connection& c, Reader& r);
// [int32 id][int32 x][int32 y][int32 rotation]
bool on_move_floor_item(Hotel& h, Connection& c, Reader& r);
// [int32 id][int32 x][int32 y][int32 height in ten-thousandths][int32 rotation]: Arcturus's UpdateFurniturePositionEvent, which
// puts the item at that height whatever is under it. Arcturus lets anyone in the room do it; here, only those who may move it.
bool on_move_floor_item_to(Hotel& h, Connection& c, Reader& r);
// [int32 id][str wall position]
bool on_move_wall_item(Hotel& h, Connection& c, Reader& r);
// [int32 category][int32 id]
bool on_pickup_item(Hotel& h, Connection& c, Reader& r);
// [int32 id][int32 state]: FurnitureClicked, for the item's interaction to answer.
bool on_toggle_floor_item(Hotel& h, Connection& c, Reader& r);
bool on_toggle_wall_item(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
