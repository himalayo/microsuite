#include "hotel/rooms/routes.hpp"

#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/floor_plan.hpp"
#include "hotel/rooms/settings.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/hand_items.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/rights.hpp"
#include "hotel/rooms/walking.hpp"

namespace hotel {

void route_rooms(Router& router) {
    namespace in = packets::in;
    route_room_settings(router);
    router.add(in::GET_OCCUPIED_TILES, on_occupied_tiles);
    router.add(in::SAVE_FLOOR_PLAN, on_save_floor_plan);
    router.limit(in::SAVE_FLOOR_PLAN, 500);  // Arcturus's FloorPlanEditorSaveEvent.getRatelimit
    router.add(in::GET_ROOM_ENTRY_TILE, on_room_entry_tile);
    router.add(in::GET_GUEST_ROOM, on_get_guest_room);
    router.add(in::ROOM_ENTER, on_room_enter);
    router.add(in::FURNITURE_ALIASES, on_furniture_aliases);
    router.add(in::ROOM_ENTRY_DATA, on_room_entry_data);
    router.add(in::HOTEL_VIEW, on_hotel_view);
    router.add(in::WALK, on_walk);
    router.add(in::TALK, on_talk);
    router.add(in::SHOUT, on_shout);
    router.add(in::WHISPER, on_whisper);
    router.add(in::START_TYPING, on_start_typing);
    router.add(in::STOP_TYPING, on_stop_typing);
    router.add(in::DANCE, on_dance);
    router.add(in::GIVE_HAND_ITEM, on_give_hand_item);
    router.add(in::DROP_HAND_ITEM, on_drop_hand_item);
    router.add(in::ACTION, on_action);
    router.add(in::RESPECT, on_respect);
    router.limit(in::RESPECT, 250);  // Arcturus's RoomUserGiveRespectEvent.getRatelimit
    router.add(in::SIGN, on_sign);
    router.add(in::SIT, on_sit);
    router.add(in::LOOK_AT, on_look_at);
    router.add(in::ROOM_GIVE_RIGHTS, on_give_rights);
    router.add(in::ROOM_TAKE_RIGHTS, on_take_rights);
    router.limit(in::ROOM_TAKE_RIGHTS, 250);  // Arcturus's RoomRemoveRightsEvent.getRatelimit
    router.add(in::ROOM_TAKE_OWN_RIGHTS, on_take_own_rights);
    router.add(in::ROOM_TAKE_ALL_RIGHTS, on_take_all_rights);
    router.add(in::ROOM_RIGHTS_LIST, on_rights_list);
    router.add(in::ROOM_KICK, on_kick);
    router.add(in::ROOM_BAN, on_ban);
    router.add(in::ROOM_UNBAN, on_unban);
    router.add(in::ROOM_BAN_LIST, on_ban_list);
    router.add(in::ROOM_MUTE_USER, on_mute_user);
    router.add(in::ROOM_MUTE, on_room_mute);
    router.add(in::ROOM_DOORBELL, on_doorbell);
    router.add(in::PLACE_ITEM, on_place_item);
    router.add(in::MOVE_FLOOR_ITEM, on_move_floor_item);
    router.add(in::MOVE_FLOOR_ITEM_TO, on_move_floor_item_to);
    router.add(in::MOVE_WALL_ITEM, on_move_wall_item);
    router.add(in::PICKUP_ITEM, on_pickup_item);
    router.add(in::TOGGLE_FLOOR_ITEM, on_toggle_floor_item);
    router.add(in::TOGGLE_WALL_ITEM, on_toggle_wall_item);
}

}  // namespace hotel
