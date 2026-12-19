// ESP32 proof of concept: a REST API that issues session tokens, and WebSocket endpoints that require one.
//
// The server itself (the REST API, /ws, /hotel, sessions, users, Redis, RCON commands) is components/hotel_core, plain C++ that runs
// anywhere that implements its platform interface; linux/ runs it on Linux. This component is the ESP32 side: Wi-Fi, and in esp/
// hotel_core's platform, its endpoints on esp_http_server, RCON on the serial port, and the LED.
//
// Every piece of session and client state is touched only from the HTTP server's task (hotel_core's "game thread"): URI handlers,
// the close callback, and the work queued with httpd_queue_work all run there, so no locks are needed.
//
// PoC limitation: this is plain HTTP / ws. Passwords and tokens cross the network unencrypted. See README.md.
#include <unistd.h>

#include <cstring>
#include <memory>
#include <utility>

#include "app.hpp"
#include "commands.hpp"
#include "rcon/commands.hpp"
#include "staff.hpp"
#include "core/config.hpp"
#include "esp/endpoints.hpp"
#include "esp/led.hpp"
#include "esp/rcon_uart.hpp"
#include "esp/server.hpp"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hotel/rooms/cycle.hpp"
#include "hotel/wired/engine.hpp"
#include "nvs_flash.h"
#include "secrets.h"  // WIFI_SSID, WIFI_PASSWORD, API_USERNAME, API_PASSWORD, REDIS_* (scripts/setup_secrets.py)

#ifndef NTP_SERVER
#define NTP_SERVER "pool.ntp.org"  // secrets.h may name another, such as the LAN's router
#endif
#ifndef HOTEL_REGISTRATIONS_PER_HOUR
#define HOTEL_REGISTRATIONS_PER_HOUR 3  // accounts one client may register an hour, as on Linux; secrets.h may set it, 0 for no limit
#endif

namespace {

const char* TAG = "ws_poc";

void on_socket_close(httpd_handle_t, int fd) {
    app::on_closed(fd);
    close(fd);
}

// Runs once a second on the HTTP server's task.
void housekeeping(void*) {
    esp::run_posted();  // in case a wake-up for posted work was lost (platform_esp.cpp)
    app::housekeeping();
}

void housekeeping_timer(void*) { httpd_queue_work(esp::g_server, housekeeping, nullptr); }

// Every half second, on the HTTP server's task like everything else in the game.
void room_tick(void*) { app::room_tick(); }
void room_tick_timer(void*) { httpd_queue_work(esp::g_server, room_tick, nullptr); }

// Every 50 ms: the rooms' wired. A tick with nothing due costs a look at an empty list.
void wired_tick(void*) { app::wired_tick(); }
void wired_tick_timer(void*) { httpd_queue_work(esp::g_server, wired_tick, nullptr); }

void start_server() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 10240;
    config.max_open_sockets = core::MAX_SOCKETS;
    config.max_uri_handlers = 16;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 3;
    config.close_fn = on_socket_close;
    ESP_ERROR_CHECK(httpd_start(&esp::g_server, &config));

    esp::start_endpoints();

    esp_timer_create_args_t timer_args{};
    timer_args.callback = housekeeping_timer;
    timer_args.name = "housekeeping";
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, 1000000));
    // And once now: what was posted before Wi-Fi was up waits for it, among it the saved hotel's first load, which failed
    // without a network; this runs it and loads again, rather than a second later.
    httpd_queue_work(esp::g_server, housekeeping, nullptr);

    esp_timer_create_args_t room_timer_args{};
    room_timer_args.callback = room_tick_timer;
    room_timer_args.name = "room_tick";
    esp_timer_handle_t room_timer;
    ESP_ERROR_CHECK(esp_timer_create(&room_timer_args, &room_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(room_timer, hotel::ROOM_TICK_US));

    esp_timer_create_args_t wired_timer_args{};
    wired_timer_args.callback = wired_tick_timer;
    wired_timer_args.name = "wired_tick";
    esp_timer_handle_t wired_timer;
    ESP_ERROR_CHECK(esp_timer_create(&wired_timer_args, &wired_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(wired_timer, hotel::WIRED_TICK_US));
}

// The board boots in 1970: its wall clock is set from NTP before the server (the game thread) starts, since the hotel judges what
// was saved by it: club days left, last logins, rents, chat log times. Without an answer in CLOCK_WAIT_MS it opens anyway, its
// clock wrong until one comes (SNTP keeps asking).
constexpr uint32_t CLOCK_WAIT_MS = 15000;
esp_ip4_addr_t g_ip{};

void open_when_the_clock_is_set(void*) {
    if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(CLOCK_WAIT_MS)) != ESP_OK)
        ESP_LOGW(TAG, "no time from %s within %lu ms: opening with the clock wrong", NTP_SERVER, (unsigned long)CLOCK_WAIT_MS);
    start_server();
    ESP_LOGI(TAG, "READY http://" IPSTR "/", IP2STR(&g_ip));
    vTaskDelete(nullptr);
}

void on_wifi_event(void*, esp_event_base_t base, int32_t id, void* data) {
    static bool opening = false;
    if (base == WIFI_EVENT && (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_STA_DISCONNECTED)) {
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        g_ip = static_cast<ip_event_got_ip_t*>(data)->ip_info.ip;
        if (opening) {  // Wi-Fi back: the server never stopped
            ESP_LOGI(TAG, "READY http://" IPSTR "/", IP2STR(&g_ip));
            return;
        }
        opening = true;
        esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG(NTP_SERVER);
        ESP_ERROR_CHECK(esp_netif_sntp_init(&sntp));
        xTaskCreate(open_when_the_clock_is_set, "clock", 3072, nullptr, 5, nullptr);
    }
}

void start_wifi() {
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
    esp::led_start();
    // The network stack before anything can open a socket: the hotel's Redis clients connect as they start (and retry until Wi-Fi is
    // up); one before lwIP is running asserts in tcpip_send_msg_wait_sem.
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    app::Config config;
    config.api = {API_USERNAME, API_PASSWORD, HOTEL_REGISTRATIONS_PER_HOUR};
#ifdef REDIS_HOST
    config.redis = {REDIS_HOST, REDIS_PORT, REDIS_PASSWORD};
#endif
    // The chat commands, the members' and the staff's, and RCON: clients of the hotel's API, in this process.
    config.clients = [](hotel::api::Api& api) {
        static const std::unique_ptr<commands::Commands> chat_commands = commands::start(api);
        static const std::unique_ptr<commands::Commands> staff_commands = staff::start(api);  // registered after the members'
        static const rcon::Client rcon_client(api);  // RCON's messages that go through the API
    };
#if defined(REDIS_HOST) && defined(PERSIST_PREFIX)
    // A build that keeps the hotel (hotel/persist) in its Redis, under this prefix, loaded at boot: hotel-conformance's esp32-board
    // driver flashes one, to start each test on its world. The board's own builds keep nothing.
    config.persist = {REDIS_HOST, REDIS_PORT, REDIS_PASSWORD};
    config.persist_prefix = PERSIST_PREFIX;
#endif
    app::start(std::move(config), [] { ESP_LOGI(TAG, "HOTEL LOADED"); });
    esp::start_rcon_uart();
    start_wifi();
}
