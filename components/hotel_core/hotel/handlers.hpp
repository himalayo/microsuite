// Incoming packets, after hotel.cpp has checked the framing.
#pragma once

#include <cstdint>

#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/connection.hpp"

namespace hotel {

// r is positioned at the packet body. Returns false to close the connection.
bool handle_packet(Connection& c, uint16_t header, Reader& r);

}  // namespace hotel
