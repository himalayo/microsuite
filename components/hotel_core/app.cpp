#include "app.hpp"

#include <utility>

#include "api/json_ws.hpp"
#include "core/clock.hpp"
#include "core/sessions.hpp"
#include "hotel/hotel.hpp"
#include "hotel/rooms/cycle.hpp"

namespace app {

namespace {
// Never destroyed: Redis replies and posted work may still reach it while the program exits.
hotel::Hotel& g_hotel = *new hotel::Hotel;
}  // namespace

void start(Config config) {
    api::start(std::move(config.api));
    ws::start();
    hotel::start(g_hotel);
    core::redis::start(std::move(config.redis));
}

void housekeeping() {
    core::g_sessions.end_expired();
    const int64_t now = core::now_us();
    ws::housekeeping(now);
    hotel::housekeeping(g_hotel, now);
}

void room_tick() { hotel::cycle_rooms(g_hotel); }

void on_closed(int conn) {
    ws::on_closed(conn);
    hotel::on_closed(g_hotel, conn);
}

bool hotel_open(int conn) { return hotel::on_open(g_hotel, conn); }

bool hotel_message(int conn, std::span<const uint8_t> bytes) { return hotel::on_message(g_hotel, conn, bytes); }

void rcon(std::string_view line, rcon::Done done) { rcon::run(g_hotel, line, std::move(done)); }

}  // namespace app
