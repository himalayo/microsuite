// ESP32 proof of concept: a REST API that issues session tokens, and WebSocket endpoints that require one.
//
//   core/    sessions, tokens, WebSocket client tables, server helpers: shared, and unaware of any protocol
//   rest/    /api/*            login, session, logout, health
//   ws/      /ws               JSON WebSocket
//   hotel/   /hotel            binary packet WebSocket
//   web/     /                 test page
//   rcon/    USB serial port   JSON admin commands, one per line
//
// Data from outside the board (clothing definitions so far) comes from Redis, through core/redis on its own task.
//
// Every piece of session and client state is touched only from the HTTP server's task: URI handlers, the close callback, and the
// housekeeping work queued with httpd_queue_work all run there, so no locks are needed.
//
// PoC limitation: this is plain HTTP / ws. Passwords and tokens cross the network unencrypted. See README.md.
#include <unistd.h>

#include <cstring>

#include "core/clock.hpp"
#include "core/config.hpp"
#include "core/led.hpp"
#include "core/redis.hpp"
#include "core/server.hpp"
#include "core/sessions.hpp"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "hotel/hotel.hpp"
#include "nvs_flash.h"
#include "rcon/rcon.hpp"
#include "rest/rest.hpp"
#include "secrets.h"  // WIFI_SSID, WIFI_PASSWORD (scripts/setup_secrets.py)
#include "web/web.hpp"
#include "ws/ws.hpp"

namespace {

const char* TAG = "ws_poc";

void on_socket_close(httpd_handle_t, int fd) {
    ws::on_socket_closed(fd);
    hotel::on_socket_closed(fd);
    close(fd);
}

// Runs once a second on the HTTP server's task.
void housekeeping(void*) {
    core::g_sessions.end_expired();
    const int64_t now = core::now_us();
    ws::housekeeping(now);
    hotel::housekeeping(now);
}

void housekeeping_timer(void*) { httpd_queue_work(core::g_server, housekeeping, nullptr); }

void start_server() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 10240;
    config.max_open_sockets = core::MAX_SOCKETS;
    config.max_uri_handlers = 16;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 3;
    config.close_fn = on_socket_close;
    ESP_ERROR_CHECK(httpd_start(&core::g_server, &config));

    web::start();
    rest::start();
    ws::start();
    hotel::start();

    esp_timer_create_args_t timer_args{};
    timer_args.callback = housekeeping_timer;
    timer_args.name = "housekeeping";
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, core::US_PER_S));
}

void on_wifi_event(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base == WIFI_EVENT && (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_STA_DISCONNECTED)) {
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto* event = static_cast<ip_event_got_ip_t*>(data);
        ESP_LOGI(TAG, "READY http://" IPSTR "/", IP2STR(&event->ip_info.ip));
        if (!core::g_server) start_server();
    }
}

void start_wifi() {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, nullptr, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi_event, nullptr, nullptr));

    wifi_config_t wifi{};
    strlcpy(reinterpret_cast<char*>(wifi.sta.ssid), WIFI_SSID, sizeof wifi.sta.ssid);
    strlcpy(reinterpret_cast<char*>(wifi.sta.password), WIFI_PASSWORD, sizeof wifi.sta.password);
    wifi.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));  // keeps WebSocket latency low
}

}  // namespace

extern "C" void app_main(void) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    core::led_start();
    core::redis::start();
    rcon::start();
    start_wifi();
}
