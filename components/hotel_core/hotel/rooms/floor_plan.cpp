#include "hotel/rooms/floor_plan.hpp"

#include <algorithm>
#include <cstdint>

#include "hotel/common/settings.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/models.hpp"

namespace hotel {

namespace {

class OccupiedTilesComposer : public Composer {
public:
    explicit OccupiedTilesComposer(const Tiles& tiles) : Composer(packets::out::OCCUPIED_TILES), tiles_(tiles) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(tiles_.size()));
        for (const auto& [x, y] : tiles_) w.i32(x).i32(y);
    }
private:
    const Tiles& tiles_;
};

class RoomEntryTileComposer : public Composer {
public:
    explicit RoomEntryTileComposer(const RoomModel& m) : Composer(packets::out::ROOM_ENTRY_TILE), m_(m) {}
protected:
    void body(Writer& w) const override { w.i32(m_.door_x()).i32(m_.door_y()).i32(m_.door_direction()); }
private:
    const RoomModel& m_;
};

}  // namespace

bool on_occupied_tiles(Hotel&, Connection& c, Reader&) {
    const Room* room = c.user->room;
    if (!room) return true;
    Tiles tiles;
    for (const RoomItem& item : room->items) {
        // As Arcturus: an item whose own tile is taken already adds none of its tiles.
        if (!item.on_floor() || std::ranges::find(tiles, std::pair{item.x, item.y}) != tiles.end()) continue;
        for (const auto& tile : map_tiles_of(*room, item_rect(item)))
            if (std::ranges::find(tiles, tile) == tiles.end()) tiles.push_back(tile);
    }
    return send(c, OccupiedTilesComposer{tiles}), true;
}

bool on_room_entry_tile(Hotel&, Connection& c, Reader&) {
    const Room* room = c.user->room;
    if (room && room->model_data) send(c, RoomEntryTileComposer{*room->model_data});
    return true;
}

bool on_save_floor_plan(Hotel& h, Connection& c, Reader&) {
    if (c.user->rank().floorplan_editor == Access::Yes) return true;
    with_texts(h, *c.user, {"floorplan.permission"}, [](Hotel&, User& u, const Settings& t) {
        alert(u, std::string(t.str("floorplan.permission", "You don't have permission to use the floorplan editor!")));
    });
    return true;
}

}  // namespace hotel
