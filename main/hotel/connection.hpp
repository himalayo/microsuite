// One /hotel WebSocket connection: the shared client fields, plus the hotel's own.
#pragma once

#include "core/clients.hpp"
#include "hotel/users.hpp"

namespace hotel {

struct Connection : core::Client {
    User* user = nullptr;   // set at login. Users are never removed from g_users, so this never dangles.
};

}  // namespace hotel
