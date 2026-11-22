// Incoming packets, after hotel.cpp has checked the framing.
#pragma once

#include <cstdint>

#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/connection.hpp"

namespace hotel {

struct Hotel;

// r is positioned at the packet body. Returns false to close the connection.
bool handle_packet(Hotel& h, Connection& c, uint16_t header, Reader& r);

}  // namespace hotel
