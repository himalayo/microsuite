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
constexpr uint16_t REQUEST_NAVIGATOR_INIT = 2110;
constexpr uint16_t NAVIGATOR_SETTINGS_SAVE = 3159;
constexpr uint16_t NAVIGATOR_LIST_COLLAPSE = 1834;
constexpr uint16_t NAVIGATOR_LIST_OPEN = 637;
constexpr uint16_t NAVIGATOR_LIST_MODE = 1202;
constexpr uint16_t NAVIGATOR_SAVED_SEARCH_ADD = 2226;
constexpr uint16_t NAVIGATOR_SAVED_SEARCH_DELETE = 1954;
constexpr uint16_t GET_USER_FLAT_CATS = 3027;
constexpr uint16_t GET_USER_EVENT_CATS = 1782;
constexpr uint16_t NAVIGATOR_SEARCH = 249;
constexpr uint16_t CAN_CREATE_ROOM = 2128;
constexpr uint16_t CREATE_ROOM = 2752;
constexpr uint16_t DELETE_ROOM = 532;
constexpr uint16_t GET_GUEST_ROOM = 2230;
constexpr uint16_t ROOM_ENTER = 2312;
constexpr uint16_t FURNITURE_ALIASES = 3898;  // Arcturus's RequestHeightmapEvent
constexpr uint16_t ROOM_ENTRY_DATA = 2300;    // Arcturus's RequestRoomHeightmapEvent
constexpr uint16_t HOTEL_VIEW = 105;          // Nitro's DESKTOP_VIEW
constexpr uint16_t WALK = 3320;
constexpr uint16_t TALK = 1314;
constexpr uint16_t SHOUT = 2085;
constexpr uint16_t WHISPER = 1543;
constexpr uint16_t START_TYPING = 1597;
constexpr uint16_t STOP_TYPING = 1474;
constexpr uint16_t DANCE = 2080;
constexpr uint16_t ACTION = 2456;  // wave, kiss, laugh, idle, jump, thumbs up
constexpr uint16_t SIGN = 1975;
constexpr uint16_t SIT = 2235;      // Nitro's UNIT_POSTURE
constexpr uint16_t LOOK_AT = 3301;  // Nitro's UNIT_LOOK
constexpr uint16_t REQUEST_INVENTORY_ITEMS = 3150;  // Nitro's USER_FURNITURE
constexpr uint16_t REQUEST_CATALOG_MODE = 1195;     // Nitro's GET_CATALOG_INDEX
constexpr uint16_t REQUEST_CATALOG_INDEX = 2529;    // Arcturus ignores it, as here
constexpr uint16_t REQUEST_CATALOG_PAGE = 412;
constexpr uint16_t CATALOG_BUY_ITEM = 3492;         // Nitro's CATALOG_PURCHASE
constexpr uint16_t REQUEST_DISCOUNT = 223;          // Nitro's GET_BUNDLE_DISCOUNT_RULESET
constexpr uint16_t REQUEST_GIFT_CONFIGURATION = 418;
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
constexpr uint16_t INVENTORY_ITEMS = 994;     // Nitro's USER_FURNITURE
constexpr uint16_t INVENTORY_REFRESH = 3151;  // Nitro's USER_FURNITURE_REFRESH
constexpr uint16_t CATALOG_MODE = 3828;
constexpr uint16_t CATALOG_PAGES_LIST = 1032;  // Nitro's CATALOG_PAGE_LIST
constexpr uint16_t CATALOG_PAGE = 804;
constexpr uint16_t PURCHASE_OK = 869;
constexpr uint16_t ALERT_PURCHASE_FAILED = 1404;
constexpr uint16_t ALERT_PURCHASE_UNAVAILABLE = 3770;
constexpr uint16_t ALERT_LIMITED_SOLD_OUT = 377;
constexpr uint16_t DISCOUNT = 2347;  // Nitro's BUNDLE_DISCOUNT_RULESET
constexpr uint16_t GIFT_CONFIGURATION = 2234;
constexpr uint16_t GENERIC_ALERT = 3801;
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
constexpr uint16_t NEW_NAVIGATOR_META_DATA = 3052;
constexpr uint16_t NEW_NAVIGATOR_SETTINGS = 518;
constexpr uint16_t NEW_NAVIGATOR_LIFTED_ROOMS = 3104;
constexpr uint16_t NEW_NAVIGATOR_COLLAPSED_CATEGORIES = 1543;
constexpr uint16_t NEW_NAVIGATOR_EVENT_CATEGORIES = 3244;
constexpr uint16_t ROOM_CATEGORIES = 1562;
constexpr uint16_t NEW_NAVIGATOR_SEARCH_RESULTS = 2690;
constexpr uint16_t CAN_CREATE_ROOM = 378;
constexpr uint16_t ROOM_CREATED = 1304;
constexpr uint16_t ROOM_DATA = 687;
constexpr uint16_t ROOM_OPEN = 758;
constexpr uint16_t ROOM_READY = 2031;  // Arcturus's RoomModelComposer
constexpr uint16_t ROOM_PAINT = 2454;
constexpr uint16_t ROOM_RIGHTS = 780;
constexpr uint16_t ROOM_OWNER = 339;
constexpr uint16_t ROOM_RIGHTS_LIST = 1284;
constexpr uint16_t ROOM_SCORE = 482;
constexpr uint16_t ROOM_EVENT = 1840;  // Arcturus's RoomPromotionMessageComposer
constexpr uint16_t HIDE_DOORBELL = 3783;
constexpr uint16_t ROOM_ENTER_ERROR = 899;
constexpr uint16_t ROOM_ACCESS_DENIED = 878;
constexpr uint16_t GENERIC_ERROR = 1600;
constexpr uint16_t ROOM_RELATIVE_MAP = 2753;
constexpr uint16_t ROOM_HEIGHT_MAP = 1301;
constexpr uint16_t ROOM_USERS = 374;
constexpr uint16_t ROOM_USER_STATUS = 1640;
constexpr uint16_t ROOM_USER_REMOVE = 2661;
constexpr uint16_t ROOM_USER_EFFECT = 1167;
constexpr uint16_t ROOM_USERS_GUILD_BADGES = 2402;
constexpr uint16_t ROOM_PANE = 749;
constexpr uint16_t ROOM_THICKNESS = 3547;
constexpr uint16_t ROOM_WALL_ITEMS = 1369;
constexpr uint16_t ROOM_FLOOR_ITEMS = 1778;
constexpr uint16_t ROOM_USER_TALK = 1446;
constexpr uint16_t ROOM_USER_SHOUT = 1036;
constexpr uint16_t ROOM_USER_WHISPER = 2704;
constexpr uint16_t ROOM_USER_TYPING = 1717;
constexpr uint16_t ROOM_USER_DANCE = 2233;
constexpr uint16_t ROOM_USER_ACTION = 1631;
constexpr uint16_t ROOM_UNIT_IDLE = 1797;
constexpr uint16_t ROOM_USER_NAME_CHANGED = 2182;
constexpr uint16_t FLOOD_COUNTER = 566;
constexpr uint16_t MUTED_WHISPER = 826;  // Nitro's REMAINING_MUTE
constexpr uint16_t HOTEL_VIEW = 122;
}  // namespace out

}  // namespace hotel::packets
