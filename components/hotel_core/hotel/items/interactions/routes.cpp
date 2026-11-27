// The packets furniture of particular kinds takes (hotel/items/interactions/interactions.hpp).
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"

namespace hotel::items {

void route(Router& router) {
    namespace in = packets::in;
    router.add(in::ROLL_DICE, on_roll_dice);
    router.add(in::CLOSE_DICE, on_close_dice);
    router.add(in::SPIN_COLOR_WHEEL, on_spin_color_wheel);
    router.add(in::ROOM_BACKGROUND, on_room_background);
    router.add(in::STACK_HELPER_HEIGHT, on_stack_helper_height);
    router.add(in::MANNEQUIN_SAVE_LOOK, on_mannequin_save_look);
    router.add(in::MANNEQUIN_SAVE_NAME, on_mannequin_save_name);
    router.add(in::FOOTBALL_GATE_SAVE_LOOK, on_football_gate_save_look);
    router.add(in::ADVERTISING_SAVE, on_advertising_save);
    router.add(in::MOODLIGHT_SETTINGS, on_moodlight_settings);
    router.add(in::MOODLIGHT_SAVE_SETTINGS, on_moodlight_save_settings);
    router.add(in::MOODLIGHT_TURN_ON, on_moodlight_turn_on);
    router.add(in::POSTIT_PLACE, on_postit_place);
    router.add(in::POSTIT_REQUEST_DATA, on_postit_request_data);
    router.add(in::POSTIT_SAVE_DATA, on_postit_save_data);
    router.add(in::POSTIT_DELETE, on_postit_delete);
    router.add(in::POSTIT_STICKY_POLE_SAVE, on_postit_sticky_pole_save);
    router.add(in::PLACE_PAINT, on_place_paint);
    router.add(in::OPEN_PRESENT, on_open_present);
    router.add(in::JUKEBOX_GET_PLAYLIST, on_jukebox_playlist);
    router.add(in::JUKEBOX_GET_NOW_PLAYING, on_jukebox_playlist);
    router.add(in::JUKEBOX_GET_USER_DISKS, on_jukebox_playlist);
    router.add(in::JUKEBOX_SONG_INFO, on_jukebox_song_info);
    router.add(in::JUKEBOX_SONG_ID, on_jukebox_song_id);
    router.add(in::JUKEBOX_ADD_DISK, on_jukebox_add_disk);
    router.add(in::JUKEBOX_REMOVE_DISK, on_jukebox_remove_disk);
    router.add(in::REDEEM_ITEM, on_redeem_item);
    router.add(in::REDEEM_CLOTHING, on_redeem_clothing);
    router.add(in::RENT_SPACE, on_rent_space);
    router.add(in::RENT_SPACE_CANCEL, on_rent_space_cancel);
    router.add(in::YOUTUBE_GET_PLAYLISTS, on_youtube_playlists);
}

}  // namespace hotel::items
