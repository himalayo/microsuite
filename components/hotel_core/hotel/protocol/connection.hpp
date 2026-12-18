// One /hotel WebSocket connection: the shared client fields, plus the hotel's own.
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

#include "core/clients.hpp"
#include "core/packets.hpp"
#include "hotel/protocol/revision.hpp"

namespace hotel {

struct User;  // hotel/users/users.hpp: the connection only points at its user

struct Connection : core::Client {
    User* user = nullptr;  // set at login, with User::connection; hotel::remove_user clears it before the user is removed
    uint32_t serial = 0;   // unique per connection, so a queued flush can tell a reused slot from the connection it was meant for
    // Packets sent since the last flush, in order, all written together by the next one (hotel.cpp).
    core::PacketList outbox;  // serialized packets
    bool flush_posted = false;  // a flush of the outbox is queued on the game thread
    Revision revision = Revision::Nitro;  // the protocol it speaks, from its ClientHello (hotel/protocol/revision.hpp)
    // When each packet the router limits (Router::limit) was last let through, by header.
    std::vector<std::pair<uint16_t, int64_t>> limited;
};

}  // namespace hotel
