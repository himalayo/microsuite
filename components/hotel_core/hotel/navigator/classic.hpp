// The navigator's room lists that Nitro asks for one at a time (the classic searches: my rooms, rights, friends, favourites,
// visited, popular, highest score, text), answered with Arcturus's PrivateRoomsComposer; favourites added and removed; popular
// tags; the rooms one may advertise; and the navigator's settings asked again. As Arcturus's RoomManager, several lists see only
// active rooms (Room::active).
#pragma once

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"

namespace hotel {

// One of the classic searches, by its header (packets::in::MY_ROOMS_SEARCH and the rest); false for a header that is not one.
// The text search reads [str text]; popular [str][int32], highest score [int32], which Arcturus ignores.
bool on_classic_search(Hotel& h, Connection& c, uint16_t header, Reader& r);
// [int32 room]: adds it, or removes it when it is a favourite already.
bool on_add_favourite(Hotel& h, Connection& c, Reader& r);
// [int32 room]
bool on_remove_favourite(Hotel& h, Connection& c, Reader& r);
// no body: the tags of the active rooms
bool on_popular_tags(Hotel& h, Connection& c, Reader& r);
// no body: the rooms the user may buy an event for
bool on_room_ad_rooms(Hotel& h, Connection& c, Reader& r);
// [str action]: Arcturus's NewNavigatorActionEvent. random_friending_room forwards to a random active room;
// predefined_noob_lobby to the lobby (the base data's hotel.room.nooblobby); anything else answers with the home room.
bool on_navigator_action(Hotel& h, Connection& c, Reader& r);
// no body: GetUserEventCats. Nitro sends it for the event categories, but Arcturus reads the header as
// RequestNavigatorSettingsEvent and answers with the navigator's settings: so does this. (The categories come with NavigatorInit.)
bool on_navigator_settings(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
