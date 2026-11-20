// The navigator's saved searches, kept per user in RAM.
#pragma once

#include <cstdint>
#include <string>

namespace hotel {

struct SavedSearch {
    int32_t id;  // per user
    std::string code;  // the navigator view: "official-root", "my", "favorites", ...
    std::string filter;
};

// What Arcturus gives every user once: official-root, my and favorites, with no filter.
inline constexpr const char* DEFAULT_SAVED_SEARCHES[] = {"official-root", "my", "favorites"};

}  // namespace hotel
