#include "hotel/rooms/models.hpp"

#include <algorithm>
#include <charconv>

namespace hotel {

namespace {

// The cache holds weak pointers: a model lives only while some room holds it.
std::vector<std::weak_ptr<const RoomModel>> g_models;

bool parse_int(std::string_view s, int32_t& out) {
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && end == s.data() + s.size();
}

std::string_view take(std::string_view& s, char sep) {
    const size_t end = s.find(sep);
    const std::string_view part = s.substr(0, end);
    s = end == std::string_view::npos ? std::string_view{} : s.substr(end + 1);
    return part;
}

// The tile in front of (x, y) in direction dir, as Arcturus's getTileInFront: 0 is north (y - 1), clockwise.
void in_front(int32_t& x, int32_t& y, int32_t dir) {
    static constexpr int8_t DX[] = {0, 1, 1, 1, 0, -1, -1, -1};
    static constexpr int8_t DY[] = {-1, -1, 0, 1, 1, 1, 0, -1};
    x += DX[dir & 7];
    y += DY[dir & 7];
}

}  // namespace

std::shared_ptr<const RoomModel> RoomModel::parse(std::string_view name, std::string_view value) {
    auto m = std::make_shared<RoomModel>();
    std::string_view club_only;
    if (!parse_int(take(value, '|'), m->door_x_) || !parse_int(take(value, '|'), m->door_y_) ||
        !parse_int(take(value, '|'), m->door_dir_) || ((club_only = take(value, '|')) != "0" && club_only != "1"))
        return nullptr;
    m->name_ = name;
    m->club_only_ = club_only == "1";
    // As Arcturus: \n dropped, rows split on \r, empty rows (a trailing \r) left out.
    m->heightmap_.reserve(value.size());
    for (const char ch : value)
        if (ch != '\n') m->heightmap_ += ch;
    for (size_t start = 0; start < m->heightmap_.size();) {
        size_t end = m->heightmap_.find('\r', start);
        if (end == std::string::npos) end = m->heightmap_.size();
        if (end > start) {
            m->row_start_.push_back(uint16_t(start));
            m->row_len_.push_back(uint16_t(end - start));
        }
        start = end + 1;
    }
    if (m->row_start_.empty() || m->heightmap_.size() > 0xFFFF || m->door_dir_ < 0 || m->door_dir_ > 7) return nullptr;
    m->width_ = m->row_len_[0];
    // The door on the map, if only as an 'x': Arcturus finds no door tile for one off it (RoomLayout.getDoorTile) and can seat nobody,
    // and units entering there would stand outside the map.
    if (m->door_x_ < 0 || m->door_y_ < 0 || m->door_x_ >= m->width_ || m->door_y_ >= m->height()) return nullptr;
    m->door_z_ = m->tile_height(m->door_x_, m->door_y_);
    if (m->door_z_ < 0) {  // a door drawn as 'x'
        int32_t fx = m->door_x_, fy = m->door_y_;
        in_front(fx, fy, m->door_dir_);
        m->door_z_ = std::max<int32_t>(m->tile_height(fx, fy), 0);
    }
    return m;
}

int32_t RoomModel::tile_height(int32_t x, int32_t y) const {
    if (y < 0 || y >= height() || x < 0 || x >= width_) return -1;
    // Arcturus stops reading a row whose length is not the first row's, so its tiles do not exist.
    if (row_len_[size_t(y)] != width_) return -1;
    const char ch = heightmap_[row_start_[size_t(y)] + size_t(x)];
    if (ch == 'x' || ch == 'X') return -1;
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'z') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'Z') return 10 + (ch - 'A');
    return 9;
}

std::shared_ptr<const RoomModel> cached_room_model(std::string_view name) {
    std::erase_if(g_models, [](const std::weak_ptr<const RoomModel>& w) { return w.expired(); });
    for (const std::weak_ptr<const RoomModel>& w : g_models)
        if (auto m = w.lock(); m && m->name() == name) return m;
    return nullptr;
}

void cache_room_model(const std::shared_ptr<const RoomModel>& model) {
    if (model && !cached_room_model(model->name())) g_models.push_back(model);
}

}  // namespace hotel
