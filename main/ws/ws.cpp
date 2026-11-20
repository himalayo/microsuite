#include "ws/ws.hpp"

#include <cstring>

#include "cJSON.h"
#include "core/clients.hpp"
#include "core/clock.hpp"
#include "core/server.hpp"
#include "core/sessions.hpp"
#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "esp_system.h"

namespace ws {

namespace {

constexpr size_t MAX_FRAME = 512;
constexpr int TICK_EVERY_S = 5;

core::ClientTable<> g_clients;
int g_seconds = 0;

// Takes ownership of msg.
bool send_json(core::Client& c, cJSON* msg) {
    char* text = cJSON_PrintUnformatted(msg);
    cJSON_Delete(msg);
    if (!text) return false;
    httpd_ws_frame_t frame{};
    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.final = true;
    frame.payload = reinterpret_cast<uint8_t*>(text);
    frame.len = strlen(text);
    const esp_err_t err = httpd_ws_send_frame_async(core::g_server, c.fd, &frame);
    cJSON_free(text);
    if (err != ESP_OK) core::client_close(c);
    return err == ESP_OK;
}

cJSON* message(const char* type) {
    cJSON* m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "type", type);
    return m;
}

void send_error(core::Client& c, const char* error) {
    cJSON* m = message("error");
    cJSON_AddStringToObject(m, "error", error);
    send_json(c, m);
}

void on_session_end(uint32_t id, const char* reason) {
    for (core::Client& c : g_clients) {
        if (c.fd < 0 || !c.authed || c.closing || c.session_id != id) continue;
        cJSON* m = message("session_ended");
        cJSON_AddStringToObject(m, "reason", reason);
        send_json(c, m);
        core::client_close(c);
    }
}

// Returns false when the connection must be closed.
bool authenticate(core::Client& c, const cJSON* json, const char* type) {
    const char* token = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "token"));
    const core::Session* s = (type && strcmp(type, "auth") == 0 && token) ? core::g_sessions.find_by_token(token) : nullptr;
    if (!s) {
        send_error(c, "auth_required");
        return false;
    }
    c.authed = true;
    c.session_id = s->id;
    cJSON* m = message("auth_ok");
    cJSON_AddStringToObject(m, "user", s->user);
    cJSON_AddNumberToObject(m, "expires_in", s->expires_in_s(core::now_us()));
    return send_json(c, m);
}

void dispatch(core::Client& c, const core::Session& s, const char* type, const char* data) {
    if (!type) {
        send_error(c, "type_required");
    } else if (strcmp(type, "echo") == 0 && data) {
        cJSON* m = message("echo");
        cJSON_AddStringToObject(m, "data", data);
        send_json(c, m);
    } else if (strcmp(type, "broadcast") == 0 && data) {
        for (core::Client& other : g_clients) {
            if (other.fd < 0 || !other.authed || other.closing) continue;
            cJSON* m = message("broadcast");
            cJSON_AddNumberToObject(m, "from", c.fd);
            cJSON_AddStringToObject(m, "user", s.user);
            cJSON_AddStringToObject(m, "data", data);
            send_json(other, m);
        }
    } else {
        send_error(c, "unknown_message");
    }
}

esp_err_t handler(httpd_req_t* req) {
    const int fd = httpd_req_to_sockfd(req);
    if (req->method == HTTP_GET) return g_clients.add(fd) ? ESP_OK : ESP_FAIL;  // the handshake has just completed

    core::Client* c = g_clients.find(fd);
    if (!c) return ESP_FAIL;

    httpd_ws_frame_t frame{};
    esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);  // length and type only
    if (err != ESP_OK) return err;
    if (frame.type != HTTPD_WS_TYPE_TEXT || !frame.final || frame.len == 0 || frame.len > MAX_FRAME) {
        core::ws_discard_payload(req, frame);
        send_error(*c, "unsupported_frame");
        return ESP_FAIL;
    }
    char buf[MAX_FRAME + 1];
    frame.payload = reinterpret_cast<uint8_t*>(buf);
    err = httpd_ws_recv_frame(req, &frame, MAX_FRAME);
    if (err != ESP_OK) return err;
    buf[frame.len] = '\0';

    cJSON* json = cJSON_ParseWithLength(buf, frame.len);
    const char* type = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "type"));
    esp_err_t result = ESP_OK;
    if (!c->authed) {
        if (!authenticate(*c, json, type)) result = ESP_FAIL;
    } else if (const core::Session* s = core::g_sessions.find_by_id(c->session_id)) {
        dispatch(*c, *s, type, cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "data")));
    } else {
        send_error(*c, "session_ended");
        result = ESP_FAIL;
    }
    cJSON_Delete(json);
    return result;
}

}  // namespace

void start() {
    core::g_sessions.add_end_listener(on_session_end);
    core::register_uri("/ws", HTTP_GET, handler, true);
}

void on_socket_closed(int fd) { g_clients.forget(fd); }

void housekeeping(int64_t now_us) {
    for (core::Client& c : g_clients) {
        if (c.fd >= 0 && !c.authed && !c.closing && now_us >= c.auth_deadline_us) {
            send_error(c, "auth_timeout");
            core::client_close(c);
        }
    }
    if (++g_seconds % TICK_EVERY_S != 0) return;
    for (core::Client& c : g_clients) {
        if (c.fd < 0 || !c.authed || c.closing) continue;
        cJSON* m = message("tick");
        cJSON_AddNumberToObject(m, "uptime_s", static_cast<double>(now_us / core::US_PER_S));
        cJSON_AddNumberToObject(m, "clients", g_clients.authed_count());
        cJSON_AddNumberToObject(m, "free_heap", esp_get_free_heap_size());
        cJSON_AddNumberToObject(m, "min_free_heap", esp_get_minimum_free_heap_size());  // the lowest since boot
        cJSON_AddNumberToObject(m, "largest_block", heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));  // biggest single allocation
        send_json(c, m);
    }
}

}  // namespace ws
