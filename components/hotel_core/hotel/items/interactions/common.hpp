// What the interaction modules share among themselves (hotel/items/interactions/interactions.hpp is what the rest of the hotel sees).
#pragma once

#include <cstdint>
#include <functional>
#include <string_view>

#include "hotel/common/random.hpp"
#include "hotel/hotel.hpp"
#include "hotel/items/interaction.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/furniture.hpp"
#include "platform/platform.hpp"

namespace hotel::items::interactions {

// Whether the item, its definition there, is one of this kind.
inline bool is(const RoomItem& item, const Interaction& kind) { return item.definition && &item.interaction() == &kind; }

// The user's room and its item with this id, of this kind (any, when null); for one with rights there.
inline ItemInRoom item_for_rights(User& u, int32_t id, const Interaction* kind = nullptr) {
    ItemInRoom at = item_in_room(u, id);
    if (at.item && kind && !is(*at.item, *kind)) return {};
    if (at.room && !has_rights(*at.room, u)) return {};
    return at;
}

// The user's room and its item with this id, of this kind.
inline ItemInRoom item_of(User& u, int32_t id, const Interaction& kind) {
    ItemInRoom at = item_in_room(u, id);
    if (!at.item || !is(*at.item, kind)) return {};  // all of it or nothing: no room or unit without the item asked for
    return at;
}

// The definition of one of the user's inventory items, from the cache or Redis, then then(definition), on the game thread. False when
// the Redis queue is full; logged as what.
bool with_definition(Hotel& h, const User& u, int32_t definition_id, std::string_view what,
                     std::function<void(const Definition&)> then);

}  // namespace hotel::items::interactions
