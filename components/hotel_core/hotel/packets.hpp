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
constexpr uint16_t ENABLE_NOTIFICATIONS = 3284;
constexpr uint16_t USER_ACHIEVEMENT_SCORE = 1968;
constexpr uint16_t IS_FIRST_LOGIN_OF_DAY = 793;
constexpr uint16_t MYSTERY_BOX_KEYS = 2833;
constexpr uint16_t BUILDERS_CLUB_EXPIRED = 1452;
constexpr uint16_t CFH_TOPICS = 325;
constexpr uint16_t FAVORITE_ROOMS_COUNT = 151;
constexpr uint16_t GAME_CENTER_GAME_LIST = 222;
constexpr uint16_t GAME_CENTER_ACCOUNT_INFO = 2893;
constexpr uint16_t USER_CLUB = 954;
constexpr uint16_t INVENTORY_ACHIEVEMENTS = 2501;
constexpr uint16_t NAVIGATOR_SAVED_SEARCHES = 3984;
}  // namespace out

}  // namespace hotel::packets
