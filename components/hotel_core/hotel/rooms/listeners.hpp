// What rooms do about what happens to users elsewhere, as listeners of the hotel's events (hotel/events.hpp), so the modules that
// change a user need not know rooms:
//   logging in (UserLoggingIn): out of the room the user was in, and their own rooms active; going offline (UserLoggedOut): out of
//     their room, again out of one a ban took them from, and their empty rooms unloaded; removed and renamed (entry.hpp);
//   their chosen effect worn by their unit, entering a room (UnitEntered) and when chosen (EffectChosen);
//   their room shown their new clothes, motto, achievement score (RoomUserData) and worn badges.
#pragma once

#include "hotel/events.hpp"

namespace hotel {

void listen_rooms(Events& events);

}  // namespace hotel
