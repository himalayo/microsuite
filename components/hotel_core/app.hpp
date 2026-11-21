// The whole hotel_core server: every module, started together. A platform calls start() once, housekeeping() once a second,
// room_tick() every half second and on_closed() for every closed WebSocket, all on the game thread, and routes each endpoint to its
// module:
//   HTTP     api::handle       (api/http.hpp)
//   /ws      ws::on_*          (api/json_ws.hpp)
//   /hotel   hotel::on_*       (hotel/hotel.hpp)
//   RCON     rcon::run         (rcon/commands.hpp), lines from wherever the platform reads them
#pragma once

#include "api/http.hpp"
#include "core/redis.hpp"

namespace app {

struct Config {
    api::Config api;
    core::redis::Config redis;  // an empty host: no Redis, every query fails
};

void start(Config config);
void housekeeping();
void room_tick();  // every hotel::ROOM_TICK_US: rooms' walking
void on_closed(int conn);  // any WebSocket, whichever endpoint it was on

}  // namespace app
