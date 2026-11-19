// Packet header IDs. Add new packets here.
#pragma once

#include <cstdint>

namespace hotel::packets {

// client -> server
namespace in {
constexpr uint16_t SECURE_LOGIN = 2419;
}

// server -> client
namespace out {
constexpr uint16_t SECURE_LOGIN_OK = 2419;  // set the real outgoing ID here
}

}  // namespace hotel::packets
