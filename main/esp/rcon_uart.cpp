#include "esp/rcon_uart.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "platform/platform.hpp"
#include "app.hpp"
#include "rcon/commands.hpp"

namespace esp {

namespace {

const char* TAG = "rcon";
constexpr uart_port_t PORT = UART_NUM_0;

void print_reply(const std::string& reply) {
    std::printf("RCON %s\n", reply.c_str());
    std::fflush(stdout);
}

void submit(std::string line) {
    if (!platform::post([line = std::move(line)] { app::rcon(line, print_reply); }))
        print_reply(rcon::reply_json(rcon::SYSTEM_ERROR, "busy"));
}

void reader_task(void*) {
    std::string line;
    bool too_long = false;
    uint8_t buf[64];
    for (;;) {
        // uart_read_bytes waits for all the bytes asked for, so wait for one, then take whatever else has already arrived.
        int n = uart_read_bytes(PORT, buf, 1, portMAX_DELAY);
        size_t more = 0;
        if (n == 1 && uart_get_buffered_data_len(PORT, &more) == ESP_OK && more > 0) {
            const int m = uart_read_bytes(PORT, buf + 1, std::min(more, sizeof buf - 1), 0);
            if (m > 0) n += m;
        }
        for (int i = 0; i < n; i++) {
            const char ch = char(buf[i]);
            if (ch == '\r') continue;
            if (ch != '\n') {
                if (line.size() < rcon::MAX_LINE)
                    line += ch;
                else
                    too_long = true;
                continue;
            }
            if (too_long)
                print_reply(rcon::reply_json(rcon::ERROR, "line too long"));
            else if (!line.empty())
                submit(line);
            line.clear();
            too_long = false;
        }
    }
}

}  // namespace

void start_rcon_uart() {
    // RX buffer only: the log keeps writing to the port through the console as before.
    esp_err_t err = uart_driver_install(PORT, 1024, 0, 0, nullptr, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install: %s", esp_err_to_name(err));
        return;
    }
    if (xTaskCreate(reader_task, "rcon", 4096, nullptr, 5, nullptr) != pdPASS) ESP_LOGE(TAG, "could not start the reader task");
}

}  // namespace esp
