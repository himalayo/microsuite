// One /hotel WebSocket connection: the shared client fields, plus the hotel's own.
#pragma once

#include <cstdint>

#include "core/clients.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

struct Connection : core::Client {
    User* user = nullptr;  // set at login, with User::connection; hotel::remove_user clears it before the user is removed
    uint32_t serial = 0;   // unique per connection, so a queued send can tell a reused fd from the connection it was meant for
};

}  // namespace hotel
