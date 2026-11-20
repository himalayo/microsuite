#include "rcon/rcon.hpp"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

#include "cJSON.h"
#include "core/server.hpp"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hotel/clothing.hpp"
#include "hotel/users.hpp"

namespace rcon {

namespace {

const char* TAG = "rcon";
constexpr uart_port_t PORT = UART_NUM_0;
constexpr size_t MAX_LINE = 256;

enum Status { OK = 0, ERROR = 1, USER_NOT_FOUND = 2, SYSTEM_ERROR = 4 };

void reply(int status, const char* message) {
    cJSON* json = cJSON_CreateObject();
    cJSON_AddNumberToObject(json, "status", status);
    cJSON_AddStringToObject(json, "message", message);
    char* text = cJSON_PrintUnformatted(json);
    std::printf("RCON %s\n", text ? text : "{\"status\":4,\"message\":\"out of memory\"}");
    std::fflush(stdout);
    cJSON_free(text);
    cJSON_Delete(json);
}

// data.user_id or data.username; nullptr when neither names a user.
hotel::User* find_user(const cJSON* data) {
    const cJSON* id = cJSON_GetObjectItemCaseSensitive(data, "user_id");
    if (cJSON_IsNumber(id)) return id->valueint > 0 ? hotel::g_users.find_by_id(id->valueint) : nullptr;  // free slots have id -1
    const char* name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data, "username"));
    return name ? hotel::g_users.find_by_username(name) : nullptr;
}

// {"user_id" or "username", "effect_id", "duration" (seconds, optional, 0 or less is permanent)}. Like an effect bought in the
// catalogue: one more of it when the user already has it, and an online user's client is told.
void give_effect(const cJSON* data) {
    hotel::User* usr = find_user(data);
    if (!usr) return reply(USER_NOT_FOUND, "user not found");
    const cJSON* effect = cJSON_GetObjectItemCaseSensitive(data, "effect_id");
    if (!cJSON_IsNumber(effect)) return reply(ERROR, "effect_id required");
    const cJSON* duration = cJSON_GetObjectItemCaseSensitive(data, "duration");
    if (duration && !cJSON_IsNumber(duration)) return reply(ERROR, "duration must be a number");
    usr->inventory.effects.create_effect(effect->valueint, duration ? duration->valueint : 86400);
    reply(OK, usr->online ? "" : "user offline; effect stored");
}

// {"user_id" or "username", "clothing_id"}: the catalog_clothing id, as Arcturus's GiveUserClothing. An online user is sent the
// new UserClothes list.
void give_clothing(const cJSON* data) {
    hotel::User* usr = find_user(data);
    if (!usr) return reply(USER_NOT_FOUND, "user not found");
    const cJSON* clothing = cJSON_GetObjectItemCaseSensitive(data, "clothing_id");
    if (!cJSON_IsNumber(clothing)) return reply(ERROR, "clothing_id required");
    if (!usr->inventory.wardrobe.add_clothing(clothing->valueint)) return reply(ERROR, "already owned");
    if (usr->online) hotel::send_user_clothes(*usr);
    reply(OK, usr->online ? "" : "user offline; clothing stored");
}

struct Command {
    const char* key;
    void (*run)(const cJSON* data);
};
constexpr Command COMMANDS[] = {
    {"giveeffect", give_effect},
    {"giveclothing", give_clothing},
};

// Runs on the server task.
void run_line(void* arg) {
    std::unique_ptr<std::string> line{static_cast<std::string*>(arg)};
    cJSON* json = cJSON_ParseWithLength(line->data(), line->size());
    if (!json) return reply(ERROR, "invalid json");
    const char* key = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "key"));
    const cJSON* data = cJSON_GetObjectItemCaseSensitive(json, "data");
    const Command* cmd = nullptr;
    for (const Command& c : COMMANDS)
        if (key && std::string_view(key) == c.key) cmd = &c;
    if (!cmd)
        reply(ERROR, "unknown key");
    else if (!cJSON_IsObject(data))
        reply(ERROR, "data must be an object");
    else
        cmd->run(data);
    cJSON_Delete(json);
}

void submit(const std::string& line) {
    if (!core::g_server) return reply(SYSTEM_ERROR, "server not started");
    auto copy = std::make_unique<std::string>(line);
    if (httpd_queue_work(core::g_server, run_line, copy.get()) != ESP_OK) return reply(SYSTEM_ERROR, "busy");
    copy.release();  // run_line owns it now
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
                if (line.size() < MAX_LINE)
                    line += ch;
                else
                    too_long = true;
                continue;
            }
            if (too_long)
                reply(ERROR, "line too long");
            else if (!line.empty())
                submit(line);
            line.clear();
            too_long = false;
        }
    }
}

}  // namespace

void start() {
    // RX buffer only: the log keeps writing to the port through the console as before.
    esp_err_t err = uart_driver_install(PORT, 1024, 0, 0, nullptr, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install: %s", esp_err_to_name(err));
        return;
    }
    if (xTaskCreate(reader_task, "rcon", 4096, nullptr, 5, nullptr) != pdPASS) ESP_LOGE(TAG, "could not start the reader task");
}

}  // namespace rcon
