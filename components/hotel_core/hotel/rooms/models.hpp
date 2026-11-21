// Room models: the shape of a room, read from Redis's room_models (see hotel/rooms/rooms.hpp) when someone enters a room and kept only
// while a room using it is occupied. Rooms with the same model share one copy, through the cache here.
//
// The heightmap is kept as the database has it, rows separated by \r (the \n dropped): the string FloorHeightMap sends, and the map
// itself. No grid is parsed out of it: tile (x, y) is a character of row y, found through row_start.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hotel {

class RoomModel {
public:
    // A model from its room_models value ("door_x|door_y|door_dir|club_only|heightmap"); nullptr when it is not well-formed.
    static std::shared_ptr<const RoomModel> parse(std::string_view name, std::string_view value);

    const std::string& name() const { return name_; }
    int32_t door_x() const { return door_x_; }
    int32_t door_y() const { return door_y_; }
    int32_t door_direction() const { return door_dir_; }
    bool club_only() const { return club_only_; }
    // The rows as FloorHeightMap sends them: separated by \r.
    const std::string& heightmap() const { return heightmap_; }
    int32_t width() const { return width_; }  // the first row's, as Arcturus's mapSizeX
    int32_t height() const { return int32_t(row_start_.size()); }

    // The height of the tile, 0 to 35 ('0' to '9', then 'a' to 'z' in any case), or -1 where there is no tile ('x', outside the
    // map, or past the end of a short row). Any other character is 9, as Arcturus's parse makes it (10 plus indexOf's -1).
    int32_t tile_height(int32_t x, int32_t y) const;
    bool is_door(int32_t x, int32_t y) const { return x == door_x_ && y == door_y_; }
    // The height a user stands at on the door: the door tile's. Arcturus opens a door drawn as 'x' when the tile in front of it is
    // a tile, and its user then stands at the invalid tile's stack height (32767), a bug: here they stand at the height of the tile
    // in front, which is what Arcturus's own doorZ is.
    int32_t door_z() const { return door_z_; }

private:
    std::string name_;
    int32_t door_x_ = 0, door_y_ = 0, door_dir_ = 2;
    bool club_only_ = false;
    std::string heightmap_;
    int32_t width_ = 0;
    std::vector<uint16_t> row_start_;  // where each row starts in heightmap_
    std::vector<uint16_t> row_len_;
    int32_t door_z_ = 0;
};

// The cached model with this name, while a room using it is occupied; nullptr otherwise.
std::shared_ptr<const RoomModel> cached_room_model(std::string_view name);
// Caches the model, so rooms that use it share it until the last one lets go.
void cache_room_model(const std::shared_ptr<const RoomModel>& model);

}  // namespace hotel
