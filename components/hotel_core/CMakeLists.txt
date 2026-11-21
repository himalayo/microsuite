# hotel_core: the hotel, in plain C++20. It needs an implementation of platform/platform.hpp, cJSON, and POSIX sockets.
# Built as an ESP-IDF component by the firmware, and as an ordinary CMake library anywhere else.
set(HOTEL_CORE_SOURCES
    app.cpp api/http.cpp api/json_ws.cpp
    core/clients.cpp core/crypto.cpp core/redis.cpp core/sessions.cpp
    hotel/achievements.cpp hotel/clothing.cpp hotel/club.cpp hotel/friends.cpp hotel/handlers.cpp hotel/hotel.cpp hotel/messenger.cpp hotel/navigation.cpp hotel/room_actions.cpp hotel/room_entry.cpp hotel/room_models.cpp hotel/rooms.cpp hotel/user_events.cpp hotel/walking.cpp hotel/users.cpp hotel/inventory/effects.cpp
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
