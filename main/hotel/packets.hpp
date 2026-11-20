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
constexpr uint16_t USER_HOME_ROOM = 2875;
constexpr uint16_t USER_EFFECTS_LIST = 340;
constexpr uint16_t EFFECTS_LIST_ADD = 2867;
constexpr uint16_t USER_CLOTHES = 1450;
}  // namespace out

}  // namespace hotel::packets
