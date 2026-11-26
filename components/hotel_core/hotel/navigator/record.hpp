// The navigator's part of a user's saved record (hotel/persist/record.hpp): favourite rooms and saved searches, as listeners of
// UserSaving and UserLoading.
#pragma once

#include "hotel/events.hpp"

namespace hotel {

void listen_navigator_record(Events& events);

}  // namespace hotel
