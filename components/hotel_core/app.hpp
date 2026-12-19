// The whole hotel_core server: every module, started together. A platform calls start() once, housekeeping() once a second,
// room_tick() every half second, wired_tick() every 50 ms and on_closed() for every closed WebSocket, all on the game thread, and
// routes each endpoint to its module:
//   HTTP     api::handle                       (api/http.hpp)
//   /ws      ws::on_*                          (api/json_ws.hpp)
//   /hotel   app::hotel_open / hotel_message   (hotel/hotel.hpp)
//   RCON     app::rcon                         (rcon/commands.hpp), lines from wherever the platform reads them
//   the API  Config::clients                   (hotel/api/api.hpp), the hotel's built-in clients
// The hotel's state (hotel::Hotel) is owned here, and handed to the hotel's modules from here.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "api/http.hpp"
#include "core/redis.hpp"
#include "rcon/commands.hpp"

namespace hotel::api {
class Api;
}

namespace app {

struct Config {
    api::Config api;
    core::redis::Config redis;  // an empty host: no Redis, every query fails
    // Where the hotel is saved (hotel/persist), on a connection of its own; an empty host: nothing is saved, and the hotel starts
    // empty every time. The board saves nothing.
    core::redis::Config persist;
    std::string persist_prefix = "hotel:";
    // The hotel's built-in clients of its API (the chat commands, components/hotel_commands): connected once the hotel is made,
    // before it opens, and kept by the platform for as long as it runs. The hotel itself knows none of them.
    std::function<void(hotel::api::Api& api)> clients;
};

// ready runs on the game thread once the hotel may open: at once, or once what was saved is loaded. Until then the platform should
// not accept connections. Loading is tried again every housekeeping() while Redis cannot be read.
void start(Config config, std::function<void()> ready = {});
void housekeeping();
void room_tick();  // every hotel::ROOM_TICK_US: rooms' walking
void wired_tick();  // every hotel::WIRED_TICK_US: what rooms' wired heard, and their delayed effects
void on_closed(int conn);  // any WebSocket, whichever endpoint it was on

// The /hotel endpoint: hotel::on_open and on_message, on the app's hotel.
bool hotel_open(int conn);
bool hotel_message(int conn, std::span<const uint8_t> bytes);

// One RCON request: rcon::run on the app's hotel.
void rcon(std::string_view line, rcon::Done done);

}  // namespace app
