// The hotel's events (core/events.hpp), published on Hotel::events. The hotel's own listeners are added, in the order they are
// told, by the Hotel constructor (hotel/hotel.cpp); others, a platform's, can be added after them at start-up.
#pragma once

#include <cstdint>

#include "core/events.hpp"

namespace hotel {

struct Hotel;
struct User;

// What changed about a user (changed:: bits, hotel/users/users.hpp), once the event that changed it is done: all of that event's
// changes to the user together, once (hotel/users/user_events.hpp). A listener may change users itself: those changes are published
// after this round.
struct UserChanged {
    const User& user;
    uint32_t what;
};

// The user is about to be removed (hotel::remove_user), and is still in the store: each listener lets go of what it holds of them,
// so nothing points at the user once they are gone. Listeners must not remove users themselves.
struct UserRemoving {
    User& user;
};

// Something between users a and b changed in Hotel::friends: their friendship, a relation either picked, or a friend request
// either way. Published at once, after the change, as often as it changes.
struct FriendsChanged {
    int32_t a, b;
};

// A room was created or removed, or a saved field of it changed (RoomStore::changed). Published at once; the room may be gone.
struct RoomChanged {
    int32_t room_id;
};

using Events = core::EventBus<Hotel, UserChanged, UserRemoving, FriendsChanged, RoomChanged>;

}  // namespace hotel
