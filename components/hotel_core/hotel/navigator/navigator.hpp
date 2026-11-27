// The navigator window's packets (Arcturus's habbohotel/navigation and messages/incoming/navigator), up to the room lists: those
// need rooms. Room categories are read-only data from Redis, loaded from the database's navigator_flatcats by
// scripts/load_navigator.py:
//   navigator:flatcats   hash id -> "min_rank|max_user_count|can_trade|public|list_type|order_num|caption_save|caption"
#pragma once

#include <charconv>
#include <cstdint>
#include <string_view>
#include <vector>

#include "core/resp.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

struct User;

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

// One room event category: Arcturus's navigator.eventcategories setting, as its default database has it.
struct EventCategory {
    int32_t id;
    std::string_view caption;
    bool visible;
};
inline constexpr EventCategory EVENT_CATEGORIES[] = {
    {1, "Hottest Events", false}, {2, "Parties & Music", true}, {3, "Role Play", true},          {4, "Help Desk", true},
    {5, "Trading", true},         {6, "Games", true},           {7, "Debates & Discussions", true}, {8, "Grand Openings", true},
    {9, "Friending", true},       {10, "Jobs", true},           {11, "Group Events", true},
};

// What Arcturus's NewNavigatorCollapsedCategoriesComposer always sends, whatever the user has collapsed (twice "category__global
// personal space" included).
inline constexpr std::string_view COLLAPSED_CATEGORIES[] = {
    "new_ads", "friend_finding", "staffpicks", "with_friends", "with_rights", "query", "recommended", "my_groups", "favorites",
    "history", "top_promotions", "campaign_target", "friends_rooms", "groups", "metadata", "history_freq", "highest_score",
    "competition", "category__Agencies", "category__Role Playing", "category__Global Chat & Discussi",
    "category__GLOBAL BUILDING AND DE", "category__global party", "category__global games", "category__global fansite",
    "category__global help", "category__Trading", "category__global personal space", "category__Habbo Life", "category__TRADING",
    "category__global official", "category__global trade", "category__global reviews", "category__global bc",
    "category__global personal space", "eventcategory__Hottest Events", "eventcategory__Parties & Music",
    "eventcategory__Role Play", "eventcategory__Help Desk", "eventcategory__Trading", "eventcategory__Games",
    "eventcategory__Debates & Discuss", "eventcategory__Grand Openings", "eventcategory__Friending", "eventcategory__Jobs",
    "eventcategory__Group Events",
};

// One list of rooms in a navigator search result (Arcturus's SearchResultList). code and query point at literals, the user's data,
// or a Redis reply: valid while the composer is sent.
struct NavigatorResultList {
    enum class Action : int32_t { None = 0, More = 1, Back = 2 };  // Arcturus's SearchAction
    std::string_view code;
    std::string_view query;
    Action action = Action::None;
    bool collapsed = false;
    bool thumbnails = false;
    std::vector<const Room*> rooms;  // in navigator_order
};

constexpr size_t NAVIGATOR_POPULAR_MAX = 35;           // Arcturus's hotel.navigator.popular.amount
constexpr size_t NAVIGATOR_CATEGORY_MAX = 10;          // hotel.navigator.popular.category.maxresults
constexpr size_t NAVIGATOR_SEARCH_MAX = 35;            // hotel.navigator.search.maxresults

// NewNavigatorInit: settings, views, lifted rooms (none), collapsed categories, saved searches and event categories, as Arcturus's
// RequestNewNavigatorDataEvent.
bool on_navigator_init(Hotel& h, Connection& c, Reader& r);
// [int32 x][int32 y][int32 width][int32 height][bool open searches][int32 unused]: remembered, sent back at the next init.
bool on_navigator_settings_save(Hotel& h, Connection& c, Reader& r);
// [str list code]: collapses that result list, or opens it.
bool on_navigator_list_collapse(Hotel& h, Connection& c, Reader& r);
bool on_navigator_list_open(Hotel& h, Connection& c, Reader& r);
// [str list code][int32 mode, 1 thumbnails]: how that result list is shown.
bool on_navigator_list_mode(Hotel& h, Connection& c, Reader& r);
// Adds a saved search to the user, with the hotel's next id, code and filter each cut at 255 characters. False, logged, when the
// user has MAX_SAVED_SEARCHES already or the ids have run out.
bool add_saved_search(Hotel& h, User& user, std::string_view code, std::string_view filter);
// [str code][str filter]: adds a saved search and sends the list.
bool on_saved_search_add(Hotel& h, Connection& c, Reader& r);
// [int32 id]: deletes that saved search and sends the list; nothing when there is none.
bool on_saved_search_delete(Hotel& h, Connection& c, Reader& r);
// GetUserFlatCats: RoomCategories, the ones the user's rank may see, after a Redis round trip; empty when Redis cannot be reached.
bool on_room_categories(Hotel& h, Connection& c, Reader& r);
// [str view][str query]: NewNavigatorSearchResults, as Arcturus's RequestNewNavigatorRoomsEvent. The views: hotel_view (popular,
// then each category's rooms, which needs the categories from Redis), myworld_view (my rooms, favourites), official_view and
// roomads_view (no public rooms or events here, so empty), favorites; a list's own code (my, popular, ...) for that list alone.
// A query ("field:value", field one of anything, owner, roomname, tag, desc) searches every room instead, into one "query" list.
bool on_navigator_search(Hotel& h, Connection& c, Reader& r);
// RequestCanCreateRoom: CanCreateRoom, the user's room count against their limit.
bool on_can_create_room(Hotel& h, Connection& c, Reader& r);
// [str name][str description][str model][int32 category][int32 max users][int32 trade mode]: a new room, after checking the model
// and the category in Redis; RoomCreated, or CanCreateRoom when the user has their limit. Anything wrong is dropped, as Arcturus
// does (it logs a scripter).
bool on_create_room(Hotel& h, Connection& c, Reader& r);
// [int32 room id]: deletes the user's own room, unless it is their home room.
bool on_delete_room(Hotel& h, Connection& c, Reader& r);
// [int32 room]: staff (acc_staff_pick) pick a loaded room for the Staff Picks, or take it off; its owner, online, progresses Spr
// when it is picked. The room's data comes back.
bool on_toggle_staff_pick(Hotel& h, Connection& c, Reader& r);

// At a user's first login, the navigator's default saved searches (DEFAULT_SAVED_SEARCHES), sent last of the login packets.
void listen_navigator(Events& events);

}  // namespace hotel
