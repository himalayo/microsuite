// The rooms' saved records (hotel/common/record.hpp): a room's saved fields, rights, bans and furniture (RoomSaving, RoomLoading),
// and the rooms a user visited last (their part of UserSaving, UserLoading).
#pragma once

namespace hotel {

struct Hotel;

void listen_rooms_record(Hotel& h);

}  // namespace hotel
