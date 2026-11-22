// One /hotel WebSocket connection: the shared client fields, plus the hotel's own.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <vector>

#include "core/clients.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

// One serialized packet, waiting in a connection's outbox. malloc'd: C++ exceptions are off on the ESP32, so a failed new would
// abort, where malloc returns nullptr.
struct OutPacket {
    struct Free {
        void operator()(uint8_t* p) const { std::free(p); }
    };
    std::unique_ptr<uint8_t[], Free> bytes;
    size_t size = 0;
};

struct Connection : core::Client {
    User* user = nullptr;  // set at login, with User::connection; hotel::remove_user clears it before the user is removed
    uint32_t serial = 0;   // unique per connection, so a queued flush can tell a reused slot from the connection it was meant for
    // Packets sent since the last flush, in order, all written together by the next one (hotel.cpp).
    std::vector<OutPacket> outbox;
    bool flush_posted = false;  // a flush of the outbox is queued on the game thread
};

}  // namespace hotel
