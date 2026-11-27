// Bots, as Arcturus's BotManager and bot events do them as Nitro sees them: one's bots in one's inventory, placing them in a room
// and picking them up, and their skills (Arcturus's BotSaveSettingsEvent): one's own clothes, chat lines, roaming, dancing, a name
// and a motto. In a room a bot is a unit (hotel/rooms/rooms.hpp) loaded with the room before its pets, shown after its users, and
// on each of the room's ticks saying its next line when it is time and, let roam, walking somewhere near.
//
// Not kept yet: buying bots, the bartender's serving and the visitor log's list of visits, the global word filter on their lines and
// names (the hotel has no global filter), and a bot following someone.
#pragma once

#include "hotel/bots/bot.hpp"

namespace hotel {

struct Hotel;
struct Connection;
class Reader;
class Router;

// BotInventory: the user's bots not in a room.
bool on_bot_inventory(Hotel& h, Connection& c, Reader& r);
// [int32 bot][int32 x][int32 y]: the user's bot into their room there, by its owner (or one who may place anyone's furniture), on a
// tile nobody stands on, free of bots, open or a seat or bed (BotError for too many bots, or another bot there; a bubble for no
// rights). It greets the room.
bool on_place_bot(Hotel& h, Connection& c, Reader& r);
// [int32 bot]: the bot out of the user's room into their inventory, by its owner (or the owner of any room), who now owns it.
bool on_pickup_bot(Hotel& h, Connection& c, Reader& r);
// [int32 bot][int32 skill]: BotSettings, one skill of a bot in the user's room, to the room's owner.
bool on_bot_settings(Hotel& h, Connection& c, Reader& r);
// [int32 bot][int32 skill][str data]: the room's owner sets a skill of a bot in it: 1 the owner's clothes, 2 its chat lines
// ("lines;#;auto;#;delay;#;random"), 3 roams or not, 4 its next dance, 5 its name, 9 its motto.
bool on_save_bot_settings(Hotel& h, Connection& c, Reader& r);

// Bots follow their rooms and owners: loaded with a room, shown to who enters, speaking and walking on its ticks, put away when it
// is unloaded and back to their owners when it is removed; one's bots in the inventory start their chat timers at login.
void listen_bots(Hotel& h);
void route_bots(Router& router);

}  // namespace hotel
