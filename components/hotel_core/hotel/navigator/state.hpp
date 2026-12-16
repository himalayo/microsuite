// The navigator's per-user state, kept in RAM: saved searches, the window's place and size, and how each result list is shown.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "hotel/users/users.hpp"

namespace hotel {

struct SavedSearch {
    int32_t id;  // the hotel's: Hotel::next_saved_search_id
    std::string code;  // the navigator view: "official-root", "my", "favorites", ...
    std::string filter;
};

// What Arcturus gives every user once: official-root, my and favorites, with no filter.
inline constexpr const char* DEFAULT_SAVED_SEARCHES[] = {"official-root", "my", "favorites"};
constexpr size_t MAX_SAVED_SEARCHES = 50;     // Arcturus has no limit; here each one costs the board's RAM
constexpr size_t SAVED_SEARCH_MAX_CHARS = 255;  // code and filter, as Arcturus cuts them

// The navigator window, as the client last saved it (Arcturus's HabboNavigatorWindowSettings, with its defaults).
struct NavigatorWindow {
    int32_t x = 100;
    int32_t y = 100;
    int32_t width = 425;
    int32_t height = 535;
    bool open_searches = false;
};

// How one result list (by its code, e.g. "popular") is shown, once the user has changed it: Arcturus's displayModes.
struct NavigatorListDisplay {
    std::string code;
    bool thumbnails = false;  // Arcturus's ListMode: list or thumbnails
    bool collapsed = false;   // Arcturus's DisplayMode: visible or collapsed
};
constexpr size_t MAX_LIST_DISPLAYS = 64;   // the codes come from the client: a bound on the RAM they take
constexpr size_t LIST_CODE_MAX_CHARS = 64;

// What the navigator keeps of each user (navigator_of(user)).
struct UserNavigator {
    std::vector<int32_t> favorite_rooms;  // room ids, in the order added (Arcturus's users_favorite_rooms)
    std::vector<SavedSearch> saved_searches;
    bool got_default_saved_searches = false;  // DEFAULT_SAVED_SEARCHES have been added and sent, on the user's first login
    NavigatorWindow window;
    std::vector<NavigatorListDisplay> lists;
};

// The user's, made the first time it is asked for (User::module_state, hotel/common/states.hpp).
inline UserNavigator& navigator_of(User& u) { return u.module_state<UserNavigator>(); }
inline const UserNavigator& navigator_of(const User& u) { return u.module_state<UserNavigator>(); }

}  // namespace hotel
