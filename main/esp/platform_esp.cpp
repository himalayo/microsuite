// hotel_core's platform interface on the ESP32. The game thread is the HTTP server's task: URI handlers, the close callback and
// work queued with httpd_queue_work all run there.
#include <cstdarg>
#include <cstdio>
#include <functional>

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

namespace {
void run_posted(void* arg) {
    auto* fn = static_cast<std::function<void()>*>(arg);
    (*fn)();
    delete fn;
}

void run_task(void* arg) {
    run_posted(arg);
    vTaskDelete(nullptr);
}
}  // namespace

bool post(std::function<void()> fn) {
    if (!esp::g_server) return false;
    auto* heap_fn = new std::function<void()>(std::move(fn));
    if (httpd_queue_work(esp::g_server, run_posted, heap_fn) == ESP_OK) return true;
    delete heap_fn;
    return false;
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

bool ws_send_text(int conn, std::string_view text) {
    httpd_ws_frame_t frame{};
    frame.final = true;
    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(text.data()));  // only read
    frame.len = text.size();
    return httpd_ws_send_frame_async(esp::g_server, conn, &frame) == ESP_OK;
}

MemoryStats memory_stats() {
    return {esp_get_free_heap_size(), esp_get_minimum_free_heap_size(), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)};
}

void close_connection(int conn) { httpd_sess_trigger_close(esp::g_server, conn); }

void activity_pulse() { esp::led_pulse(); }

}  // namespace platform
