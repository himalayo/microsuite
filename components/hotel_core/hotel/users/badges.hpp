// The badges a user has and wears (inventory::BadgesComponent): showing them, wearing them, and the staff badges a user may keep.
#pragma once

#include "hotel/events.hpp"

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// InventoryBadges: the user's badges and those worn, as Arcturus's RequestInventoryBadgesEvent.
bool on_request_badges(Hotel& h, Connection& c, Reader& r);
// [int32 user id]: UserBadges, the badges that user wears, online or not; none when there is no such user.
bool on_request_wearing_badges(Hotel& h, Connection& c, Reader& r);
// ([int32 slot][str code]) up to 5 times: the badges worn from now on, and UserBadges with them to the user's room, or to the user
// when in none. Nitro sends only the slots it fills; Arcturus reads all 5 and, past the end, stops before telling anyone.
bool on_wear_badges(Hotel& h, Connection& c, Reader& r);

// At login, as Arcturus's loadBadges: a rank's badge (ADM, the Administrator's) is taken from a user without that rank.
void listen_badges(Events& events);

}  // namespace hotel
