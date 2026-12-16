// The room categories (Arcturus's navigator_flatcats), in Redis's navigator:flatcats hash: what a room's settings may pick, and the
// navigator lists (hotel/navigator/).
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "core/resp.hpp"

namespace hotel {

// One room category, as views into a Redis reply: valid while the reply is.
struct RoomCategory {
    int32_t id = 0;
    int32_t min_rank = 0;
    int32_t max_user_count = 0;
    bool can_trade = false;
    bool official = false;  // the public column
    int32_t list_type = 0;  // 0 list, 1 thumbnails
    int32_t order = 0;
    std::string_view caption_save;
    std::string_view caption;
};

// One hash entry: false when it is not well-formed.
bool parse_room_category(std::string_view id, std::string_view value, RoomCategory& out);

// The categories in HGETALL navigator:flatcats' reply, in Arcturus's order (highest id first). Entries that are not well-formed are
// left out. False when the reply is not an array of id, value pairs.
bool read_room_categories(const core::resp::Reply& reply, std::vector<RoomCategory>& out);

}  // namespace hotel
