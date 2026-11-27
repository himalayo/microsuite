// What a user carries in their hand (Arcturus's RoomUnit.handItem): a drink from a vending machine, handed on to someone else by
// walking up to them, dropped, or gone by itself after HAND_ITEM_S. Shown to everyone in the room, and to who comes in.
#pragma once

#include <cstdint>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

constexpr int64_t HAND_ITEM_S = 100;  // hotel.rooms.handitem.time

// Room.giveHandItem: the unit carries item (0: nothing), shown to the room.
void give_hand_item(Room& room, RoomUnit& unit, int32_t item);

// [int32 user]: Arcturus's RoomUserGiveHandItemEvent: the user walks up to the other (who may walk on), and hands over what they
// carry once next to them, or once they can get no closer (RoomUnitWalkToRoomUnit's both outcomes); not when they walk elsewhere.
bool on_give_hand_item(Hotel& h, Connection& c, Reader& r);
// Arcturus's RoomUserDropHandItemEvent.
bool on_drop_hand_item(Hotel& h, Connection& c, Reader& r);

void listen_hand_items(Hotel& h);

}  // namespace hotel
