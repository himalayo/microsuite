// Packet header IDs. Add new packets here.
#pragma once

#include <cstdint>

namespace hotel::packets {

// client -> server
namespace in {
constexpr uint16_t SECURE_LOGIN = 2419;
constexpr uint16_t USER_DATA_REQUEST = 357;
constexpr uint16_t REQUEST_ACHIEVEMENTS = 219;
constexpr uint16_t REQUEST_CREDITS = 273;
constexpr uint16_t REQUEST_FRIENDS_INIT = 2781;
constexpr uint16_t FRIEND_REQUESTS = 2448;
constexpr uint16_t ACCEPT_FRIEND_REQUESTS = 137;
constexpr uint16_t DECLINE_FRIEND_REQUESTS = 2890;
constexpr uint16_t REQUEST_FRIEND = 3157;
constexpr uint16_t REMOVE_FRIENDS = 1689;
constexpr uint16_t CHANGE_RELATION = 3768;
constexpr uint16_t SEARCH_USER = 1210;
constexpr uint16_t FRIEND_PRIVATE_MESSAGE = 3567;
constexpr uint16_t REQUEST_USER_CLUB = 3166;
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
constexpr uint16_t ACHIEVEMENT_LIST = 305;
constexpr uint16_t ACHIEVEMENT_PROGRESS = 2107;
constexpr uint16_t ACHIEVEMENT_UNLOCKED = 806;
constexpr uint16_t ADD_USER_BADGE = 2493;
constexpr uint16_t ADD_HABBO_ITEM = 2103;
constexpr uint16_t USER_POINTS = 2275;
constexpr uint16_t NAVIGATOR_SAVED_SEARCHES = 3984;
constexpr uint16_t USER_CREDITS = 3475;
constexpr uint16_t USER_CURRENCY = 2018;
constexpr uint16_t MESSENGER_INIT = 1605;
constexpr uint16_t FRIENDS = 3130;
constexpr uint16_t LOAD_FRIEND_REQUESTS = 280;
constexpr uint16_t UPDATE_FRIEND = 2800;
constexpr uint16_t FRIEND_REQUEST_ERROR = 892;
constexpr uint16_t NEW_FRIEND_REQUEST = 2219;
constexpr uint16_t USER_SEARCH_RESULT = 973;
constexpr uint16_t FRIEND_CHAT_MESSAGE = 1587;
}  // namespace out

}  // namespace hotel::packets
