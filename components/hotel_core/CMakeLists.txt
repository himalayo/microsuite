# hotel_core: the hotel, in plain C++20. It needs an implementation of platform/platform.hpp, cJSON, and POSIX sockets.
# Built as an ESP-IDF component by the firmware, and as an ordinary CMake library anywhere else.
set(HOTEL_CORE_SOURCES
    app.cpp api/http.cpp api/json_ws.cpp
    core/accounts.cpp core/address.cpp core/clients.cpp core/crypto.cpp core/hasher.cpp core/packets.cpp core/redis.cpp core/sessions.cpp
    core/wipe.cpp
    hotel/hotel.cpp hotel/handshake.cpp hotel/login.cpp hotel/protocol/router.cpp hotel/protocol/revision.cpp hotel/protocol/revision_win63.cpp hotel/common/settings.cpp
    hotel/hotel_view/hotel_view.cpp
    hotel/catalog/catalog.cpp hotel/catalog/club_gifts.cpp hotel/catalog/info.cpp hotel/catalog/pages.cpp hotel/catalog/purchase.cpp hotel/catalog/recycler.cpp hotel/catalog/routes.cpp
    hotel/inventory/badges.cpp hotel/inventory/club.cpp hotel/inventory/effects.cpp hotel/inventory/items.cpp hotel/inventory/record.cpp hotel/inventory/wardrobe.cpp
    hotel/items/definitions.cpp hotel/items/interaction.cpp
    hotel/items/interactions/decor.cpp hotel/items/interactions/default.cpp hotel/items/interactions/dice.cpp
    hotel/items/interactions/moodlight.cpp hotel/items/interactions/postit.cpp hotel/items/interactions/redeem.cpp
    hotel/items/interactions/gift.cpp hotel/items/interactions/jukebox.cpp hotel/items/interactions/youtube.cpp hotel/items/interactions/vending.cpp hotel/items/interactions/rentable.cpp hotel/items/interactions/routes.cpp hotel/items/interactions/stacking.cpp hotel/items/interactions/traits.cpp
    hotel/messenger/friend_graph.cpp hotel/messenger/friends.cpp hotel/messenger/rooms.cpp
    hotel/navigator/navigator.cpp hotel/navigator/record.cpp hotel/navigator/routes.cpp
    hotel/persist/persist.cpp
    hotel/rooms/chat.cpp hotel/rooms/cycle.cpp hotel/rooms/entry.cpp hotel/rooms/expressions.cpp hotel/rooms/listeners.cpp hotel/rooms/record.cpp hotel/rooms/routes.cpp hotel/navigator/classic.cpp hotel/rooms/models.cpp hotel/rooms/rights.cpp hotel/rooms/settings.cpp hotel/crafting/crafting.cpp hotel/rooms/floor_plan.cpp hotel/rooms/furniture.cpp
    hotel/rooms/pathfinding.cpp hotel/rooms/rooms.cpp hotel/rooms/walking.cpp hotel/rooms/hand_items.cpp hotel/rooms/categories.cpp
    hotel/common/fields.cpp
    hotel/users/achievement_rules.cpp hotel/users/achievements.cpp hotel/users/appearance.cpp hotel/users/badges.cpp hotel/users/camera.cpp hotel/users/clothing.cpp hotel/users/effects.cpp hotel/users/furniture.cpp hotel/users/ignoring.cpp hotel/users/naming.cpp hotel/users/profile.cpp hotel/users/record.cpp hotel/users/routes.cpp hotel/users/tour.cpp hotel/users/settings.cpp hotel/users/talents.cpp hotel/users/activity.cpp hotel/users/club.cpp hotel/users/user_events.cpp hotel/users/wardrobe.cpp hotel/users/users.cpp
    hotel/forums/forum.cpp hotel/forums/handlers.cpp hotel/forums/listeners.cpp hotel/forums/record.cpp hotel/forums/routes.cpp
    hotel/api/api.cpp hotel/api/api.pb.cpp hotel/api/codec.cpp hotel/api/link.cpp hotel/api/local.cpp hotel/rooms/api.cpp hotel/rooms/rooms.pb.cpp hotel/users/api.cpp hotel/users/users.pb.cpp
    hotel/inventory/api.cpp hotel/inventory/inventory.pb.cpp hotel/bots/api.cpp hotel/bots/bots.pb.cpp hotel/pets/api.cpp hotel/pets/pets.pb.cpp
    hotel/common/settings_api.cpp hotel/common/settings.pb.cpp
    hotel/commands/api.cpp hotel/commands/commands.pb.cpp hotel/wallet/api.cpp hotel/wallet/wallet.pb.cpp
    hotel/moderation/api.cpp hotel/moderation/moderation.pb.cpp
    hotel/api/client.cpp hotel/rooms/rooms.api.cpp hotel/users/users.api.cpp hotel/inventory/inventory.api.cpp hotel/bots/bots.api.cpp
    hotel/pets/pets.api.cpp hotel/common/settings.api.cpp hotel/commands/commands.api.cpp hotel/wallet/wallet.api.cpp
    hotel/moderation/moderation.api.cpp
    hotel/games/games.cpp hotel/bots/bot.cpp hotel/bots/bots.cpp hotel/trading/trading.cpp hotel/guides/guides.cpp hotel/wired/wired.cpp hotel/wired/engine.cpp hotel/wired/boxes.cpp
    hotel/marketplace/market.cpp hotel/marketplace/marketplace.cpp
    hotel/pets/handlers.cpp hotel/pets/horses.cpp hotel/pets/kinds.cpp hotel/pets/packages.cpp hotel/pets/pet.cpp hotel/pets/plants.cpp hotel/pets/record.cpp hotel/pets/rooms.cpp hotel/pets/routes.cpp hotel/pets/types.cpp
    hotel/groups/groups.cpp hotel/groups/handlers.cpp hotel/groups/listeners.cpp hotel/groups/membership.cpp hotel/groups/parts.cpp hotel/groups/record.cpp hotel/groups/routes.cpp
    hotel/moderation/chatlog.cpp hotel/moderation/issues.cpp hotel/moderation/listeners.cpp hotel/moderation/record.cpp hotel/moderation/reports.cpp hotel/moderation/routes.cpp hotel/moderation/sanctions.cpp hotel/moderation/tickets.cpp hotel/moderation/tool.cpp
    rcon/commands.cpp)

if(ESP_PLATFORM)
    idf_component_register(SRCS ${HOTEL_CORE_SOURCES}
                           INCLUDE_DIRS "."
                           REQUIRES json lwip nanopb)
    target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++20>)
else()
    add_library(hotel_core STATIC ${HOTEL_CORE_SOURCES})
    target_include_directories(hotel_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(hotel_core PUBLIC cxx_std_20)
    target_link_libraries(hotel_core PUBLIC cjson nanopb)  # the platform's build defines the cjson target; nanopb is ../nanopb
endif()
