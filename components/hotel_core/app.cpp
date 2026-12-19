#include "app.hpp"

#include <utility>

#include "api/json_ws.hpp"
#include "core/accounts.hpp"
#include "core/clock.hpp"
#include "core/sessions.hpp"
#include "hotel/hotel.hpp"
#include "hotel/persist/persist.hpp"
#include "hotel/rooms/cycle.hpp"

namespace app {

namespace {
const char* TAG = "app";

// Never destroyed: Redis replies and posted work may still reach them while the program exits.
hotel::Hotel& g_hotel = *new hotel::Hotel;
core::redis::Client& g_persist_redis = *new core::redis::Client;
hotel::persist::Saver* g_saver = nullptr;  // when the hotel is saved
std::function<void()> g_ready;             // until it is loaded

void load() {
    g_saver->start([](bool loaded) {
        if (!loaded) return LOGW(TAG, "the saved hotel could not be loaded: trying again");
        if (auto ready = std::exchange(g_ready, {})) ready();
    });
}
}  // namespace

void start(Config config, std::function<void()> ready) {
    api::start(std::move(config.api));
    ws::start();
    hotel::start(g_hotel);
    if (config.clients) config.clients(g_hotel.api);
    core::redis::start(std::move(config.redis));
    if (config.persist.host.empty()) {
        if (ready) ready();
        return;
    }
    const std::string where = config.persist.host + ":" + std::to_string(config.persist.port);
    g_persist_redis.start(std::move(config.persist), "persist");
    g_saver = new hotel::persist::Saver(
        g_hotel,
        {[](std::vector<core::redis::Command> c, core::redis::Done d) { return g_persist_redis.query(std::move(c), std::move(d)); },
         std::move(config.persist_prefix)});
    g_ready = std::move(ready);
    LOGI(TAG, "loading the saved hotel from %s", where.c_str());
    load();
}

void housekeeping() {
    core::g_sessions.end_expired();
    const int64_t now = core::now_us();
    ws::housekeeping(now);
    hotel::housekeeping(g_hotel, now);
    if (g_saver && g_saver->saving())
        g_saver->housekeeping();
    else if (g_saver && g_ready)
        load();
}

void room_tick() { hotel::cycle_rooms(g_hotel); }

void wired_tick() { hotel::tick_wired(g_hotel); }

void on_closed(int conn) {
    ws::on_closed(conn);
    hotel::on_closed(g_hotel, conn);
}

bool hotel_open(int conn) { return hotel::on_open(g_hotel, conn); }

bool hotel_message(int conn, std::span<const uint8_t> bytes) { return hotel::on_message(g_hotel, conn, bytes); }

void rcon(std::string_view line, rcon::Done done) { rcon::run(g_hotel, line, std::move(done)); }

}  // namespace app
