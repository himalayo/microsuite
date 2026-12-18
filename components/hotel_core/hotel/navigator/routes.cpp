#include "hotel/navigator/routes.hpp"

#include "hotel/navigator/classic.hpp"
#include "hotel/navigator/navigator.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"

namespace hotel {

namespace {

// Each of the old navigator's searches has a packet of its own, and one handler.
template <uint16_t Header>
bool on_one_classic_search(Hotel& h, Connection& c, Reader& r) {
    return on_classic_search(h, c, Header, r);
}

}  // namespace

void route_navigator(Router& router) {
    namespace in = packets::in;
    router.add(in::REQUEST_NAVIGATOR_INIT, on_navigator_init);
    router.add(in::NAVIGATOR_SETTINGS_SAVE, on_navigator_settings_save);
    router.add(in::NAVIGATOR_LIST_COLLAPSE, on_navigator_list_collapse);
    router.add(in::NAVIGATOR_LIST_OPEN, on_navigator_list_open);
    router.add(in::NAVIGATOR_LIST_MODE, on_navigator_list_mode);
    router.add(in::NAVIGATOR_SAVED_SEARCH_ADD, on_saved_search_add);
    router.add(in::NAVIGATOR_SAVED_SEARCH_DELETE, on_saved_search_delete);
    router.add(in::GET_USER_FLAT_CATS, on_room_categories);
    router.add(in::GET_USER_EVENT_CATS, on_navigator_settings);
    router.add(in::MY_ROOMS_SEARCH, on_one_classic_search<in::MY_ROOMS_SEARCH>);
    router.add(in::MY_ROOM_RIGHTS_SEARCH, on_one_classic_search<in::MY_ROOM_RIGHTS_SEARCH>);
    router.add(in::MY_FRIENDS_ROOMS_SEARCH, on_one_classic_search<in::MY_FRIENDS_ROOMS_SEARCH>);
    router.add(in::ROOMS_WHERE_MY_FRIENDS_ARE, on_one_classic_search<in::ROOMS_WHERE_MY_FRIENDS_ARE>);
    router.add(in::MY_FAVOURITE_ROOMS_SEARCH, on_one_classic_search<in::MY_FAVOURITE_ROOMS_SEARCH>);
    router.add(in::MY_ROOM_HISTORY_SEARCH, on_one_classic_search<in::MY_ROOM_HISTORY_SEARCH>);
    router.add(in::POPULAR_ROOMS_SEARCH, on_one_classic_search<in::POPULAR_ROOMS_SEARCH>);
    router.add(in::ROOMS_WITH_HIGHEST_SCORE_SEARCH, on_one_classic_search<in::ROOMS_WITH_HIGHEST_SCORE_SEARCH>);
    router.add(in::ROOM_TEXT_SEARCH, on_one_classic_search<in::ROOM_TEXT_SEARCH>);
    router.limit(in::ROOM_TEXT_SEARCH, 500);  // Arcturus's SearchRoomsEvent.getRatelimit
    router.add(in::MY_GUILD_BASES_SEARCH, on_one_classic_search<in::MY_GUILD_BASES_SEARCH>);
    router.add(in::PROMOTED_ROOMS_SEARCH, on_one_classic_search<in::PROMOTED_ROOMS_SEARCH>);
    router.add(in::ADD_FAVOURITE_ROOM, on_add_favourite);
    router.add(in::REMOVE_FAVOURITE_ROOM, on_remove_favourite);
    router.add(in::POPULAR_ROOM_TAGS, on_popular_tags);
    router.add(in::ROOM_AD_ROOMS, on_room_ad_rooms);
    router.add(in::NAVIGATOR_ACTION, on_navigator_action);
    router.add(in::NAVIGATOR_SEARCH, on_navigator_search);
    router.add(in::CAN_CREATE_ROOM, on_can_create_room);
    router.add(in::CREATE_ROOM, on_create_room);
    router.add(in::DELETE_ROOM, on_delete_room);
    router.limit(in::DELETE_ROOM, 500);  // Arcturus's RequestDeleteRoomEvent.getRatelimit
    router.add(in::TOGGLE_STAFF_PICK, on_toggle_staff_pick);
}

}  // namespace hotel
