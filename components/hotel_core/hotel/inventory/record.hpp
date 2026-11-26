// The inventory's part of a user's saved record (hotel/persist/record.hpp): badges, furniture, Habbo Club periods and gifts,
// avatar effects, clothing and saved outfits, as listeners of UserSaving and UserLoading.
#pragma once

#include "hotel/events.hpp"

namespace hotel::inventory {

void listen_record(Events& events);

}  // namespace hotel::inventory
