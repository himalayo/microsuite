// Packet header IDs. Add new packets here.
#pragma once

#include <cstdint>

namespace hotel::packets {

namespace in {     // client -> server
constexpr uint16_t SECURE_LOGIN = 2419;
}

namespace out {    // server -> client
constexpr uint16_t SECURE_LOGIN_OK = 2419;   // set the real outgoing ID here
}

}  // namespace hotel::packets
