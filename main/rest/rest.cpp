#include "rest/rest.hpp"

#include <strings.h>

#include <algorithm>
#include <cstdio>

#include "cJSON.h"
#include "core/clock.hpp"
#include "core/config.hpp"
#include "core/crypto.hpp"
#include "core/server.hpp"
#include "core/sessions.hpp"
#include "esp_http_server.h"
#include "esp_log.h"
#include "secrets.h"  // API_USERNAME, API_PASSWORD

namespace rest {

namespace {

using core::US_PER_S;

const char* TAG = "rest";
constexpr size_t MAX_BODY = 256;
constexpr int LOCKOUT_MAX_S = 30;

int64_t g_lockout_until_us = 0;
int g_failed_logins = 0;

// Takes ownership of body.
esp_err_t send_json(httpd_req_t* req, const char* status, cJSON* body) {
    char* text = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (!text) return httpd_resp_send_500(req);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const esp_err_t err = httpd_resp_sendstr(req, text);
    cJSON_free(text);
    return err;
}

esp_err_t send_error(httpd_req_t* req, const char* status, const char* error) {
    cJSON* b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "error", error);
    return send_json(req, status, b);
}

esp_err_t send_unauthorized(httpd_req_t* req) {
    httpd_resp_set_hdr(req, "WWW-Authenticate", "Bearer");
    return send_error(req, "401 Unauthorized", "invalid_token");
}

core::Session* bearer_session(httpd_req_t* req) {
    char header[96];
    const size_t len = httpd_req_get_hdr_value_len(req, "Authorization");
    if (len == 0 || len >= sizeof header) return nullptr;
    if (httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof header) != ESP_OK) return nullptr;
    if (strncasecmp(header, "Bearer ", 7) != 0) return nullptr;
    return core::g_sessions.find_by_token(header + 7);
}

bool read_body(httpd_req_t* req, char* buf, size_t cap) {
    if (req->content_len == 0 || req->content_len >= cap) return false;
    size_t got = 0;
    while (got < req->content_len) {
        const int r = httpd_req_recv(req, buf + got, req->content_len - got);
        if (r <= 0) return false;
        got += r;
    }
    buf[got] = '\0';
    return true;
}

bool credentials_ok(const char* user, const char* password) {
    // Both comparisons always run, on digests of equal length.
    const bool u = core::digest_equal(core::sha256(user), core::sha256(API_USERNAME));
    const bool p = core::digest_equal(core::sha256(password), core::sha256(API_PASSWORD));
    return u & p;
}

esp_err_t login_handler(httpd_req_t* req) {
    const int64_t now = core::now_us();
    if (now < g_lockout_until_us) {
        char retry[12];
        snprintf(retry, sizeof retry, "%d", static_cast<int>((g_lockout_until_us - now) / US_PER_S) + 1);
        httpd_resp_set_hdr(req, "Retry-After", retry);
        return send_error(req, "429 Too Many Requests", "too_many_attempts");
    }

    if (req->content_len >= MAX_BODY) {
        send_error(req, "413 Content Too Large", "body_too_large");
        return ESP_FAIL;    // closes the socket instead of draining the body
    }
    char body[MAX_BODY];
    if (!read_body(req, body, sizeof body)) return send_error(req, "400 Bad Request", "invalid_body");
    cJSON* json = cJSON_Parse(body);
    const char* user = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "username"));
    const char* password = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "password"));
    if (!user || !password) {
        cJSON_Delete(json);
        return send_error(req, "400 Bad Request", "username_and_password_required");
    }

    if (!credentials_ok(user, password)) {
        cJSON_Delete(json);
        g_failed_logins = std::min(g_failed_logins + 1, 16);
        const int wait_s = std::min(1 << std::min(g_failed_logins - 1, 5), LOCKOUT_MAX_S);
        g_lockout_until_us = now + wait_s * US_PER_S;
        ESP_LOGW(TAG, "failed login (%d in a row), locked for %d s", g_failed_logins, wait_s);
        return send_error(req, "401 Unauthorized", "invalid_credentials");
    }
    g_failed_logins = 0;

    int ttl_s = core::SESSION_TTL_S;
    const cJSON* ttl = cJSON_GetObjectItemCaseSensitive(json, "ttl_s");
    if (cJSON_IsNumber(ttl)) ttl_s = std::clamp(ttl->valueint, core::SESSION_TTL_MIN_S, core::SESSION_TTL_S);

    char token[65];
    core::Session* s = core::g_sessions.create(user, ttl_s, token);
    cJSON_Delete(json);
    if (!s) return send_error(req, "503 Service Unavailable", "too_many_sessions");

    ESP_LOGI(TAG, "session %lu created for %s, %d s", static_cast<unsigned long>(s->id), s->user, ttl_s);
    cJSON* b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "token", token);
    cJSON_AddStringToObject(b, "token_type", "Bearer");
    cJSON_AddNumberToObject(b, "expires_in", ttl_s);
    return send_json(req, "200 OK", b);
}

esp_err_t session_handler(httpd_req_t* req) {
    const core::Session* s = bearer_session(req);
    if (!s) return send_unauthorized(req);
    cJSON* b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "user", s->user);
    cJSON_AddNumberToObject(b, "session_id", s->id);
    cJSON_AddNumberToObject(b, "expires_in", s->expires_in_s(core::now_us()));
    return send_json(req, "200 OK", b);
}

esp_err_t logout_handler(httpd_req_t* req) {
    const core::Session* s = bearer_session(req);
    if (!s) return send_unauthorized(req);
    core::g_sessions.end(s->id, "logout");
    cJSON* b = cJSON_CreateObject();
    cJSON_AddBoolToObject(b, "ok", true);
    return send_json(req, "200 OK", b);
}

esp_err_t health_handler(httpd_req_t* req) {
    cJSON* b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "status", "ok");
    cJSON_AddNumberToObject(b, "uptime_s", static_cast<double>(core::now_us() / US_PER_S));
    return send_json(req, "200 OK", b);
}

esp_err_t not_found_handler(httpd_req_t* req, httpd_err_code_t) { return send_error(req, "404 Not Found", "not_found"); }

}  // namespace

void start() {
    core::register_uri("/api/health", HTTP_GET, health_handler);
    core::register_uri("/api/login", HTTP_POST, login_handler);
    core::register_uri("/api/session", HTTP_GET, session_handler);
    core::register_uri("/api/logout", HTTP_POST, logout_handler);
    httpd_register_err_handler(core::g_server, HTTPD_404_NOT_FOUND, not_found_handler);
}

}  // namespace rest
