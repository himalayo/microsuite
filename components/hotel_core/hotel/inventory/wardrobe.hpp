#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace hotel::inventory {

// The clothing a user owns, as catalog_clothing ids. The definitions (name, figure set ids) are in Redis, loaded from the
// database by scripts/load_clothing.py: see hotel/users/clothing.hpp.
class WardrobeComponent {
public:
    bool owns(int32_t clothing_id) const { return std::ranges::find(clothing_, clothing_id) != clothing_.end(); }

    // False when the user already owns it.
    bool add_clothing(int32_t clothing_id) {
        if (owns(clothing_id)) return false;
        clothing_.push_back(clothing_id);
        return true;
    }

    // In the order they were added.
    std::span<const int32_t> clothing() const { return clothing_; }

private:
    std::vector<int32_t> clothing_;
};

}  // namespace hotel::inventory
