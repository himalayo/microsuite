// Heap probes (platform::heap_probe), for finding where memory peaks on the board. Built in only with HOTEL_HEAP_PROBES, which a
// secrets.h may define: each probe restarts ESP-IDF's local minimum of the free heap, so the lowest it fell to between two probes
// is known, and keeps it in a ring. GET /debug/heap lists the ring as text, oldest first, one probe a line:
//   <µs since boot> <free now> <lowest since the probe before> <n> <what>
// and empties it. Without HOTEL_HEAP_PROBES the probes do nothing and the URI is not there.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include "esp/endpoints.hpp"
#include "esp/server.hpp"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "platform/platform.hpp"
#include "secrets.h"

namespace {

#ifdef HOTEL_HEAP_PROBES
struct Probe {
    int64_t us;
    uint32_t free_now;
    uint32_t lowest;
    int32_t n;
    char what[32];
};
constexpr size_t PROBES = 400;
std::array<Probe, PROBES> g_probes;
size_t g_next = 0;   // where the next probe goes
size_t g_count = 0;  // how many are kept, up to PROBES
std::mutex g_mutex;
bool g_started = false;

esp_err_t list_handler(httpd_req_t* req) {
    std::string out;
    {
        std::lock_guard lock(g_mutex);
        out.reserve(g_count * 48);
        char line[96];
        for (size_t i = 0; i < g_count; i++) {
            const Probe& p = g_probes[(g_next + PROBES - g_count + i) % PROBES];
            std::snprintf(line, sizeof line, "%lld %lu %lu %ld %s\n", (long long)p.us, (unsigned long)p.free_now, (unsigned long)p.lowest,
                          (long)p.n, p.what);
            out += line;
        }
        g_count = 0;
    }
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, out.data(), out.size());
}
#endif

}  // namespace

namespace platform {

bool heap_probing() {
#ifdef HOTEL_HEAP_PROBES
    return true;
#else
    return false;
#endif
}

void heap_probe([[maybe_unused]] std::string_view what, [[maybe_unused]] int32_t n) {
#ifdef HOTEL_HEAP_PROBES
    std::lock_guard lock(g_mutex);
    const uint32_t lowest = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);  // since the last probe, once monitoring has started
    const uint32_t free_now = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    if (g_started) heap_caps_monitor_local_minimum_free_size_stop();
    g_started = heap_caps_monitor_local_minimum_free_size_start() == ESP_OK;
    Probe& p = g_probes[g_next];
    p.us = esp_timer_get_time();
    p.free_now = free_now;
    p.lowest = lowest;
    p.n = n;
    const size_t len = std::min(what.size(), sizeof p.what - 1);
    std::memcpy(p.what, what.data(), len);
    p.what[len] = '\0';
    g_next = (g_next + 1) % PROBES;
    g_count = std::min(g_count + 1, PROBES);
#endif
}

}  // namespace platform

namespace esp {

void start_heap_probes() {
#ifdef HOTEL_HEAP_PROBES
    platform::heap_probe("probes start");
    register_uri("/debug/heap", HTTP_GET, list_handler);
#endif
}

}  // namespace esp
