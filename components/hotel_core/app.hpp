// The whole hotel_core server: every module, started together. A platform calls start() once, housekeeping() once a second,
// room_tick() every half second and on_closed() for every closed WebSocket, all on the game thread, and routes each endpoint to its
// module:
//   HTTP     api::handle                       (api/http.hpp)
//   /ws      ws::on_*                          (api/json_ws.hpp)
//   /hotel   app::hotel_open / hotel_message   (hotel/hotel.hpp)
//   RCON     app::rcon                         (rcon/commands.hpp), lines from wherever the platform reads them
// The hotel's state (hotel::Hotel) is owned here, and handed to the hotel's modules from here.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "api/http.hpp"
#include "core/redis.hpp"
#include "rcon/commands.hpp"

namespace app {

struct Config {
    api::Config api;
    core::redis::Config redis;  // an empty host: no Redis, every query fails
};

void start(Config config);
void housekeeping();
void room_tick();  // every hotel::ROOM_TICK_US: rooms' walking
void on_closed(int conn);  // any WebSocket, whichever endpoint it was on

// The /hotel endpoint: hotel::on_open and on_message, on the app's hotel.
bool hotel_open(int conn);
bool hotel_message(int conn, std::span<const uint8_t> bytes);

// One RCON request: rcon::run on the app's hotel.
void rcon(std::string_view line, rcon::Done done);

}  // namespace app
