# hotel_core: the hotel, in plain C++20. It needs an implementation of platform/platform.hpp, cJSON, and POSIX sockets.
# Built as an ESP-IDF component by the firmware, and as an ordinary CMake library anywhere else.
set(HOTEL_CORE_SOURCES
    app.cpp api/http.cpp api/json_ws.cpp
    core/accounts.cpp core/clients.cpp core/crypto.cpp core/hasher.cpp core/packets.cpp core/redis.cpp core/sessions.cpp
    hotel/handlers.cpp hotel/hotel.cpp
    hotel/catalog/catalog.cpp hotel/catalog/pages.cpp hotel/catalog/purchase.cpp
    hotel/inventory/badges.cpp hotel/inventory/effects.cpp hotel/inventory/furniture.cpp hotel/inventory/items.cpp
    hotel/items/definitions.cpp
    hotel/messenger/friend_graph.cpp hotel/messenger/friends.cpp
    hotel/navigator/navigator.cpp
    hotel/persist/persist.cpp
    hotel/rooms/chat.cpp hotel/rooms/cycle.cpp hotel/rooms/entry.cpp hotel/rooms/expressions.cpp hotel/rooms/models.cpp
    hotel/rooms/pathfinding.cpp hotel/rooms/rooms.cpp hotel/rooms/walking.cpp
    hotel/users/achievements.cpp hotel/users/clothing.cpp hotel/users/club.cpp hotel/users/user_events.cpp hotel/users/users.cpp
    rcon/commands.cpp)

if(ESP_PLATFORM)
    idf_component_register(SRCS ${HOTEL_CORE_SOURCES}
                           INCLUDE_DIRS "."
                           REQUIRES json lwip)
    target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++20>)
else()
    add_library(hotel_core STATIC ${HOTEL_CORE_SOURCES})
    target_include_directories(hotel_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(hotel_core PUBLIC cxx_std_20)
    target_link_libraries(hotel_core PUBLIC cjson)  # the platform's build defines the cjson target
endif()
