// hotel_core's platform interface on the ESP32. The game thread is the HTTP server's task: URI handlers, the close callback and
// work queued with httpd_queue_work all run there.
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>

#include "esp/led.hpp"
#include "esp/server.hpp"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"
#include "platform/platform.hpp"

namespace platform {

int64_t now_us() { return esp_timer_get_time(); }

int64_t wall_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void random_bytes(std::span<uint8_t> out) { esp_fill_random(out.data(), out.size()); }

Digest sha256(std::string_view data) {
    Digest d;
    mbedtls_sha256(reinterpret_cast<const unsigned char*>(data.data()), data.size(), d.data(), 0);
    return d;
}

void log(Level level, const char* tag, const char* fmt, ...) {
    char msg[192];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof msg, fmt, args);
    va_end(args);
    switch (level) {
        case Level::Info:
            ESP_LOGI(tag, "%s", msg);
            break;
        case Level::Warn:
            ESP_LOGW(tag, "%s", msg);
            break;
        case Level::Error:
            ESP_LOGE(tag, "%s", msg);
            break;
    }
}

// Posted work waits in g_posted, and one httpd_queue_work per burst wakes the server task to run it all. Not one httpd_queue_work per
// item: each is a UDP datagram to the server's own loopback socket, whose mailbox holds only LWIP_UDP_RECVMBOX_SIZE (6), and a
// datagram that arrives to a full mailbox is dropped while sendto still reports success. A login that replaced a connection queued
// 7 and lost its last packet. A wake-up can still be lost that way, so housekeeping also runs the queue, once a second.
namespace {
constexpr size_t MAX_POSTED = 64;

std::mutex g_posted_mutex;
std::deque<std::function<void()>> g_posted;
bool g_wake_queued = false;  // a run_posted_work is on its way through httpd_queue_work

void run_posted_work(void*) { esp::run_posted(); }

void run_task(void* arg) {
    auto* fn = static_cast<std::function<void()>*>(arg);
    (*fn)();
    delete fn;
    vTaskDelete(nullptr);
}
}  // namespace

// Work posted before the server (the game thread) has started, before Wi-Fi is up, waits for it: its housekeeping, which starts
// with it, runs the queue within a second. Refusing it lost answers that came early, such as a Redis query failing at boot, and
// with them whatever waited for one (the saved hotel's load).
bool post(std::function<void()> fn) {
    bool wake;
    {
        std::lock_guard lock(g_posted_mutex);
        if (g_posted.size() >= MAX_POSTED) return false;
        g_posted.push_back(std::move(fn));
        wake = !g_wake_queued;
        g_wake_queued = true;
    }
    if (wake && (!esp::g_server || httpd_queue_work(esp::g_server, run_posted_work, nullptr) != ESP_OK)) {
        std::lock_guard lock(g_posted_mutex);
        g_wake_queued = false;  // housekeeping runs it instead
    }
    return true;
}

bool spawn(const char* name, size_t stack_bytes, std::function<void()> fn) {
    auto* heap_fn = new std::function<void()>(std::move(fn));
    if (xTaskCreate(run_task, name, stack_bytes, heap_fn, 5, nullptr) == pdPASS) return true;
    delete heap_fn;
    return false;
}

bool ws_send_binary(int conn, std::span<const uint8_t> bytes) {
    httpd_ws_frame_t frame{};
    frame.final = true;
    frame.type = HTTPD_WS_TYPE_BINARY;
    frame.payload = const_cast<uint8_t*>(bytes.data());  // only read
    frame.len = bytes.size();
    return httpd_ws_send_frame_async(esp::g_server, conn, &frame) == ESP_OK;
}

// httpd queues each frame on its own: there is nothing to gather them into.
bool ws_send_binaries(int conn, core::PacketList messages) {
    heap_probe("send", conn);
    for (const core::Packet& m : messages)
        if (!ws_send_binary(conn, m.span())) return false;
    heap_probe("send done", conn);
    return true;
}

bool ws_send_text(int conn, std::string_view text) {
    httpd_ws_frame_t frame{};
    frame.final = true;
    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(text.data()));  // only read
    frame.len = text.size();
    return httpd_ws_send_frame_async(esp::g_server, conn, &frame) == ESP_OK;
}

size_t allocated_size(void* block) { return block ? heap_caps_get_allocated_size(block) : 0; }

MemoryStats memory_stats() {
    return {esp_get_free_heap_size(), esp_get_minimum_free_heap_size(), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)};
}

void close_connection(int conn) { httpd_sess_trigger_close(esp::g_server, conn); }

void activity_pulse() { esp::led_pulse(); }

}  // namespace platform

namespace esp {

void run_posted() {
    for (;;) {
        std::function<void()> fn;
        {
            std::lock_guard lock(platform::g_posted_mutex);
            if (platform::g_posted.empty()) {
                platform::g_wake_queued = false;
                return;
            }
            fn = std::move(platform::g_posted.front());
            platform::g_posted.pop_front();
        }
        fn();  // may post more; they run in this same loop, in order
    }
}

}  // namespace esp
