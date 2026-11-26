// The user's own part of their saved record (hotel/persist/record.hpp), as listeners of UserSaving and UserLoading.
#pragma once

#include "hotel/events.hpp"

namespace hotel {

void listen_user_record(Events& events);

}  // namespace hotel
