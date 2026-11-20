#include "api/http.hpp"

#include <strings.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>

#include "api/page.hpp"
#include "cJSON.h"
#include "core/clock.hpp"
#include "core/config.hpp"
#include "core/crypto.hpp"
#include "core/sessions.hpp"
#include "platform/platform.hpp"

namespace api {

namespace {

using core::US_PER_S;

const char* TAG = "rest";
constexpr int LOCKOUT_MAX_S = 30;
constexpr size_t MAX_AUTHORIZATION = 95;

Config g_config;
int64_t g_lockout_until_us = 0;
int g_failed_logins = 0;

// Takes ownership of body.
Response json(int status, cJSON* body) {
    Response r;
    r.status = status;
    char* text = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (!text) {
        r.status = 500;
        r.body = "{\"error\":\"out_of_memory\"}";
        return r;
    }
    r.body = text;
    cJSON_free(text);
    r.headers.emplace_back("Cache-Control", "no-store");
    return r;
}

Response error(int status, const char* message) {
    cJSON* b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "error", message);
    return json(status, b);
}

Response unauthorized() {
    Response r = error(401, "invalid_token");
    r.headers.emplace_back("WWW-Authenticate", "Bearer");
    return r;
}

core::Session* bearer_session(std::string_view authorization) {
    if (authorization.size() > MAX_AUTHORIZATION || authorization.size() < 7) return nullptr;
    if (strncasecmp(authorization.data(), "Bearer ", 7) != 0) return nullptr;
    return core::g_sessions.find_by_token(authorization.substr(7));
}

bool credentials_ok(const char* user, const char* password) {
    // Both comparisons always run, on digests of equal length.
    const bool u = core::digest_equal(core::sha256(user), core::sha256(g_config.username));
    const bool p = core::digest_equal(core::sha256(password), core::sha256(g_config.password));
    return u & p;
}

Response login(const Request& req) {
    const int64_t now = core::now_us();
    if (now < g_lockout_until_us) {
        Response r = error(429, "too_many_attempts");
        r.headers.emplace_back("Retry-After", std::to_string((g_lockout_until_us - now) / US_PER_S + 1));
        return r;
    }
    if (req.content_length >= MAX_BODY) {
        Response r = error(413, "body_too_large");
        r.close = true;  // instead of reading the body
        return r;
    }
    if (req.content_length == 0 || req.body.size() != req.content_length) return error(400, "invalid_body");

    cJSON* body = cJSON_ParseWithLength(req.body.data(), req.body.size());
    const char* user = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body, "username"));
    const char* password = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(body, "password"));
    if (!user || !password) {
        cJSON_Delete(body);
        return error(400, "username_and_password_required");
    }
    if (g_config.password.empty() || !credentials_ok(user, password)) {
        cJSON_Delete(body);
        g_failed_logins = std::min(g_failed_logins + 1, 16);
        const int wait_s = std::min(1 << std::min(g_failed_logins - 1, 5), LOCKOUT_MAX_S);
        g_lockout_until_us = now + wait_s * US_PER_S;
        LOGW(TAG, "failed login (%d in a row), locked for %d s", g_failed_logins, wait_s);
        return error(401, "invalid_credentials");
    }
    g_failed_logins = 0;

    int ttl_s = core::SESSION_TTL_S;
    const cJSON* ttl = cJSON_GetObjectItemCaseSensitive(body, "ttl_s");
    if (cJSON_IsNumber(ttl)) ttl_s = std::clamp(ttl->valueint, core::SESSION_TTL_MIN_S, core::SESSION_TTL_S);

    char token[65];
    core::Session* s = core::g_sessions.create(user, ttl_s, token);
    cJSON_Delete(body);
    if (!s) return error(503, "too_many_sessions");

    LOGI(TAG, "session %lu created for %s, %d s", static_cast<unsigned long>(s->id), s->user, ttl_s);
    cJSON* b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "token", token);
    cJSON_AddStringToObject(b, "token_type", "Bearer");
    cJSON_AddNumberToObject(b, "expires_in", ttl_s);
    return json(200, b);
}

Response session(const Request& req) {
    const core::Session* s = bearer_session(req.authorization);
    if (!s) return unauthorized();
    cJSON* b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "user", s->user);
    cJSON_AddNumberToObject(b, "session_id", s->id);
    cJSON_AddNumberToObject(b, "expires_in", s->expires_in_s(core::now_us()));
    return json(200, b);
}

Response logout(const Request& req) {
    const core::Session* s = bearer_session(req.authorization);
    if (!s) return unauthorized();
    core::g_sessions.end(s->id, "logout");
    cJSON* b = cJSON_CreateObject();
    cJSON_AddBoolToObject(b, "ok", true);
    return json(200, b);
}

Response health(const Request&) {
    cJSON* b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "status", "ok");
    cJSON_AddNumberToObject(b, "uptime_s", static_cast<double>(core::now_us() / US_PER_S));
    return json(200, b);
}

Response page(const Request&) {
    Response r;
    r.content_type = "text/html";
    r.body = INDEX_HTML;
    return r;
}

struct Route {
    const char* method;
    const char* path;
    Response (*handler)(const Request&);
};
constexpr Route ROUTES[] = {
    {"GET", "/api/health", health}, {"POST", "/api/login", login}, {"GET", "/api/session", session},
    {"POST", "/api/logout", logout}, {"GET", "/", page},
};

}  // namespace

const char* Response::status_line() const {
    switch (status) {
        case 200: return "200 OK";
        case 400: return "400 Bad Request";
        case 401: return "401 Unauthorized";
        case 404: return "404 Not Found";
        case 405: return "405 Method Not Allowed";
        case 413: return "413 Content Too Large";
        case 429: return "429 Too Many Requests";
        case 503: return "503 Service Unavailable";
        default: return "500 Internal Server Error";
    }
}

void start(Config config) { g_config = std::move(config); }

Response handle(const Request& req) {
    const std::string_view path = req.path.substr(0, req.path.find('?'));
    bool path_known = false;
    for (const Route& r : ROUTES) {
        if (path != r.path) continue;
        path_known = true;
        if (req.method == r.method) return r.handler(req);
    }
    return path_known ? error(405, "method_not_allowed") : error(404, "not_found");
}

}  // namespace api
