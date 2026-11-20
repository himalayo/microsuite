#include "api/json_ws.hpp"

#include <cstring>
#include <string>

#include "cJSON.h"
#include "core/clients.hpp"
#include "core/clock.hpp"
#include "core/sessions.hpp"
#include "platform/platform.hpp"

namespace ws {

namespace {

constexpr int TICK_EVERY_S = 5;

core::ClientTable<> g_clients;
int g_seconds = 0;

// Takes ownership of msg.
bool send_json(core::Client& c, cJSON* msg) {
    char* text = cJSON_PrintUnformatted(msg);
    cJSON_Delete(msg);
    if (!text) return false;
    const bool ok = platform::ws_send_text(c.fd, text);
    cJSON_free(text);
    if (!ok) core::client_close(c);
    return ok;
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

}  // namespace

void start() { core::g_sessions.add_end_listener(on_session_end); }

bool on_open(int conn) { return g_clients.add(conn) != nullptr; }

bool on_message(int conn, std::string_view text) {
    core::Client* c = g_clients.find(conn);
    if (!c || text.empty() || text.size() > MAX_FRAME) return false;
    cJSON* json = cJSON_ParseWithLength(text.data(), text.size());
    const char* type = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "type"));
    bool keep = true;
    if (!c->authed) {
        keep = authenticate(*c, json, type);
    } else if (const core::Session* s = core::g_sessions.find_by_id(c->session_id)) {
        dispatch(*c, *s, type, cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "data")));
    } else {
        send_error(*c, "session_ended");
        keep = false;
    }
    cJSON_Delete(json);
    return keep;
}

bool on_unsupported_frame(int conn) {
    if (core::Client* c = g_clients.find(conn)) send_error(*c, "unsupported_frame");
    return false;
}

void on_closed(int conn) { g_clients.forget(conn); }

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
        const platform::MemoryStats mem = platform::memory_stats();
        cJSON_AddNumberToObject(m, "free_heap", static_cast<double>(mem.free_bytes));
        cJSON_AddNumberToObject(m, "min_free_heap", static_cast<double>(mem.min_free_bytes));  // the lowest since start
        cJSON_AddNumberToObject(m, "largest_block", static_cast<double>(mem.largest_block));  // biggest single allocation
        send_json(c, m);
    }
}

}  // namespace ws
