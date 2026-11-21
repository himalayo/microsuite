#include "app.hpp"

#include <utility>

#include "api/json_ws.hpp"
#include "core/clock.hpp"
#include "core/sessions.hpp"
#include "hotel/hotel.hpp"
#include "hotel/rooms/walking.hpp"

namespace app {

void start(Config config) {
    api::start(std::move(config.api));
    ws::start();
    hotel::start();
    core::redis::start(std::move(config.redis));
}

void housekeeping() {
    core::g_sessions.end_expired();
    const int64_t now = core::now_us();
    ws::housekeeping(now);
    hotel::housekeeping(now);
}

void room_tick() { hotel::cycle_rooms(); }

void on_closed(int conn) {
    ws::on_closed(conn);
    hotel::on_closed(conn);
}

}  // namespace app
