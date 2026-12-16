// The interactions that do more than the room's generic furniture code (hotel/rooms/furniture.hpp), as Arcturus's HabboItem
// subclasses do: each module here has its Interaction (hotel/items/interaction.hpp) for the room to ask, the packets of its own, and
// listeners on the hotel's events for what happens to its items (clicks, room ticks, the room going quiet).
//
//   default.cpp    InteractionDefault's click: those with rights step the state on
//   dice.cpp       dice and the wheel of fortune: rolled, they land on a random state a moment later
//   stacking.cpp   stack helpers, magic tiles and multiheight furniture
//   decor.cpp      toners, mannequins, football gates, ad backgrounds, love locks, clothing; wallpaper, floors and landscapes
//   moodlight.cpp  mood lights and the room's presets
//   postit.cpp     stickies and the sticky pole
//   rentable.cpp   rentable spaces
//   redeem.cpp     cashing in coins and clothing
//   gift.cpp       gifts: what the client sees of one, and opening it
//   jukebox.cpp    the jukebox: the room's playlist of song disks, and playing it
//   vending.cpp    vending machines: walking up to one, and being handed a drink
//   traits.cpp     song disks, which differ from the ordinary item only in what the room asks of them
//   (hotel/items/interaction.cpp has those that differ only in a few flags)
//
// Packets: each handler reads its own body and checks the user is logged in; false when the packet is malformed.
#pragma once

#include "hotel/hotel.hpp"
#include "hotel/items/interaction.hpp"
#include "hotel/protocol/codec.hpp"

namespace hotel {
class Router;
}

namespace hotel::items {

// Adds every module's listeners to the rooms' events (the Hotel constructor).
void listen(RoomEvents& events);
// The packets furniture of particular kinds takes (dice, mood lights, stickies, ...: hotel/protocol/router.hpp).
void route(Router& router);

namespace interactions {

// Each module's Interactions, for interaction_for to hand out.
const Interaction& dice();
const Interaction& color_wheel();
const Interaction& stack_helper();
const Interaction& walk_magic();
const Interaction& multi_height();
const Interaction& background_toner();
const Interaction& mannequin();
const Interaction& football_gate();
const Interaction& room_ads();
const Interaction& love_lock();
const Interaction& clothing();
const Interaction& dimmer();
const Interaction& postit();
const Interaction& rentable_space();
const Interaction& song_disk();
const Interaction& gift();
const Interaction& jukebox();
const Interaction& vending_machine();
const Interaction& vending_machine_no_sides();
const Interaction& youtube_tv();

// What each module listens for.
void listen_default(RoomEvents& events);
void listen_dice(RoomEvents& events);
void listen_decor(RoomEvents& events);
void listen_rentable(RoomEvents& events);
void listen_gifts(RoomEvents& events);
void listen_jukebox(RoomEvents& events);
void listen_vending(RoomEvents& events);

}  // namespace interactions

// dice.cpp. [int32 id]: rolls a dice the user stands next to, or closes it.
bool on_roll_dice(Hotel& h, Connection& c, Reader& r);
bool on_close_dice(Hotel& h, Connection& c, Reader& r);
// [int32 id]: those with rights spin a wheel of fortune, which stops on a random state 3 s later (Arcturus's InteractionColorWheel).
bool on_spin_color_wheel(Hotel& h, Connection& c, Reader& r);

// stacking.cpp. [int32 id][int32 height in hundredths, or -100 for the top of what is under it]: Arcturus's
// SetStackHelperHeightEvent.
bool on_stack_helper_height(Hotel& h, Connection& c, Reader& r);

// decor.cpp.
// [int32 id][int32 hue][int32 saturation][int32 brightness]: Arcturus's RoomBackgroundEvent.
bool on_room_background(Hotel& h, Connection& c, Reader& r);
// [int32 id]: the owner's clothes onto a mannequin.
bool on_mannequin_save_look(Hotel& h, Connection& c, Reader& r);
// [int32 id][str name]
bool on_mannequin_save_name(Hotel& h, Connection& c, Reader& r);
// [int32 id][str gender][str look]
bool on_football_gate_save_look(Hotel& h, Connection& c, Reader& r);
// [int32 id][int32 n]([str key][str value])*(n/2): Arcturus's AdvertisingSaveEvent.
bool on_advertising_save(Hotel& h, Connection& c, Reader& r);
// [int32 inventory id]: a wallpaper, floor or landscape onto the room (Arcturus's RoomPlacePaintEvent).
bool on_place_paint(Hotel& h, Connection& c, Reader& r);

// moodlight.cpp.
// The room's mood light presets, to anyone in it (Arcturus's MoodLightSettingsEvent).
bool on_moodlight_settings(Hotel& h, Connection& c, Reader& r);
// [int32 preset][int32 background only: 2][str colour][int32 intensity][bool apply]: for those with rights.
bool on_moodlight_save_settings(Hotel& h, Connection& c, Reader& r);
// Switches the room's mood lights on with the enabled preset, or off (anyone: Arcturus checks rights only in group rooms).
bool on_moodlight_turn_on(Hotel& h, Connection& c, Reader& r);

// postit.cpp. Stickies (Arcturus's InteractionPostIt), their extradata "colour text":
// [int32 inventory id][str wall position]: put up by those with rights, or by anyone in a room with a sticky pole.
bool on_postit_place(Hotel& h, Connection& c, Reader& r);
// [int32 id]: its colour and text.
bool on_postit_request_data(Hotel& h, Connection& c, Reader& r);
// [int32 id][str colour][str text]
bool on_postit_save_data(Hotel& h, Connection& c, Reader& r);
// [int32 id]: taken down and thrown away, by its owner.
bool on_postit_delete(Hotel& h, Connection& c, Reader& r);
// [int32 id][str location][str colour][str text]: a sticky just put up through the sticky pole gets its text, and goes to the room's
// owner (Arcturus's SavePostItStickyPoleEvent).
bool on_postit_sticky_pole_save(Hotel& h, Connection& c, Reader& r);

// rentable.cpp. Rentable spaces (Arcturus's InteractionRentableSpace), their extradata "renter:end", rented while the end is to
// come.
// [int32 id]: renting needs Habbo Club, which nobody has here, so it is always refused; the widget says why.
bool on_rent_space(Hotel& h, Connection& c, Reader& r);
// [int32 id]: the room's owner ends the rent; the renter's furniture on the space goes back to them.
bool on_rent_space_cancel(Hotel& h, Connection& c, Reader& r);

// gift.cpp. [int32 id]: the room's owner (or one who owns every room) opens a gift in it (Arcturus's OpenRecycleBoxEvent).
bool on_open_present(Hotel& h, Connection& c, Reader& r);

// jukebox.cpp.
// The room's playlist, the user's song disks and what plays (Arcturus answers its three requests alike).
bool on_jukebox_playlist(Hotel& h, Connection& c, Reader& r);
// [int32 n][int32 song]*: the songs' details, those there are.
bool on_jukebox_song_info(Hotel& h, Connection& c, Reader& r);
// [str code]: the song's id, when there is such a song.
bool on_jukebox_song_id(Hotel& h, Connection& c, Reader& r);
// [int32 disk][int32 slot]: one with rights adds a disk of theirs to the room's playlist.
bool on_jukebox_add_disk(Hotel& h, Connection& c, Reader& r);
// [int32 index]: one with rights takes the disk out of the playlist, back to its owner.
bool on_jukebox_remove_disk(Hotel& h, Connection& c, Reader& r);

// youtube.cpp. [int32 id]: a video TV's playlists: never any (youtube.cpp), so a ConnectionError.
bool on_youtube_playlists(Hotel& h, Connection& c, Reader& r);

// redeem.cpp.
// [int32 id]: its owner cashes in a CF_<credits> coin (Arcturus's RedeemItemEvent; credits only, as no other currency is kept).
bool on_redeem_item(Hotel& h, Connection& c, Reader& r);
// [int32 id]: its owner, with rights, turns a clothing item into the clothes it stands for (Arcturus's RedeemClothingEvent).
bool on_redeem_clothing(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel::items
