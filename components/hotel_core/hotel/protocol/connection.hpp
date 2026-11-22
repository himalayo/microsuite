// One /hotel WebSocket connection: the shared client fields, plus the hotel's own.
#pragma once

#include <cstdint>
#include <vector>

#include "core/clients.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

struct Connection : core::Client {
    User* user = nullptr;  // set at login, with User::connection; hotel::remove_user clears it before the user is removed
    uint32_t serial = 0;   // unique per connection, so a queued flush can tell a reused slot from the connection it was meant for
    // Packets sent since the last flush, in order, all written together by the next one (hotel.cpp).
    std::vector<platform::Bytes> outbox;  // serialized packets
    bool flush_posted = false;  // a flush of the outbox is queued on the game thread
};

}  // namespace hotel
