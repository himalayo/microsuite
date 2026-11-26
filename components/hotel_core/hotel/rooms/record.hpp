// The rooms' saved records (hotel/persist/record.hpp): a room's saved fields, rights, bans and furniture (RoomSaving, RoomLoading),
// and the rooms a user visited last (their part of UserSaving, UserLoading).
#pragma once

#include "hotel/events.hpp"

namespace hotel {

void listen_rooms_record(Events& events);

}  // namespace hotel
