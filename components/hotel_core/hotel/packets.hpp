// Packet header IDs. Add new packets here.
#pragma once

#include <cstdint>

namespace hotel::packets {

// client -> server
namespace in {
constexpr uint16_t SECURE_LOGIN = 2419;
constexpr uint16_t USER_DATA_REQUEST = 357;
}

// server -> client
namespace out {
constexpr uint16_t SECURE_LOGIN_OK = 2491;
constexpr uint16_t USER_HOME_ROOM = 2875;
constexpr uint16_t USER_EFFECTS_LIST = 340;
constexpr uint16_t EFFECTS_LIST_ADD = 2867;
constexpr uint16_t USER_CLOTHES = 1450;
constexpr uint16_t NEW_USER_IDENTITY = 3738;
constexpr uint16_t USER_DATA = 2725;
constexpr uint16_t USER_PERMISSIONS = 411;
constexpr uint16_t AVAILABILITY_STATUS_MESSAGE = 2033;
constexpr uint16_t PING = 3928;
}  // namespace out

}  // namespace hotel::packets
