#include "api/http.hpp"

#include <strings.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <optional>
#include <unordered_map>

#include "api/page.hpp"
#include "cJSON.h"
#include "core/accounts.hpp"
#include "core/clock.hpp"
#include "core/hasher.hpp"
#include "core/config.hpp"
#include "core/crypto.hpp"
#include "core/sessions.hpp"
#include "platform/platform.hpp"

namespace api {

namespace {

using core::US_PER_S;

const char* TAG = "rest";
constexpr int LOCKOUT_MAX_S = 30;
constexpr int64_t LOCKOUT_FORGET_US = 15 * 60 * US_PER_S;  // a client's failures are forgotten this long after its last one
constexpr size_t MAX_AUTHORIZATION = 95;

Config g_config;

// Failed logins in a row, per client address ("" for those the platform cannot tell apart).
struct Lockout {
    int failures = 0;
    int64_t until_us = 0;  // refused until then
    int64_t last_us = 0;   // the last failure
};
std::unordered_map<std::string, Lockout> g_lockouts;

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

// The {"username","password","ttl_s"?} body of a login or a registration, parsed. ok is false when an error response was sent instead.
struct Credentials {
    cJSON* json = nullptr;
    const char* username = nullptr;
    const char* password = nullptr;
    int ttl_s = core::SESSION_TTL_S;

    Credentials() = default;
    Credentials(const Credentials&) = delete;
    Credentials& operator=(const Credentials&) = delete;
    ~Credentials() { cJSON_Delete(json); }
};

// Reads req's body into c; an error response when it is not well-formed.
std::optional<Response> read_credentials(const Request& req, Credentials& c) {
    if (req.content_length >= MAX_BODY) {
        Response r = error(413, "body_too_large");
        r.close = true;  // instead of reading the body
        return r;
    }
    if (req.content_length == 0 || req.body.size() != req.content_length) return error(400, "invalid_body");
    c.json = cJSON_ParseWithLength(req.body.data(), req.body.size());
    c.username = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(c.json, "username"));
    c.password = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(c.json, "password"));
    if (!c.username || !c.password) return error(400, "username_and_password_required");
    const cJSON* ttl = cJSON_GetObjectItemCaseSensitive(c.json, "ttl_s");
    if (cJSON_IsNumber(ttl)) c.ttl_s = std::clamp(ttl->valueint, core::SESSION_TTL_MIN_S, core::SESSION_TTL_S);
    return std::nullopt;
}

// A new session for the account: {"token","token_type","expires_in"}.
Response new_session(int status, const core::Account& account, int ttl_s, std::string_view client) {
    char token[65];
    core::Session* s = core::g_sessions.create(account.username, ttl_s, token);
    if (!s) return error(503, "too_many_sessions");
    const std::string from = client.empty() ? "?" : std::string(client);
    LOGI(TAG, "session %lu created for %s, %d s, from %s", static_cast<unsigned long>(s->id), s->user, ttl_s, from.c_str());
    cJSON* b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "token", token);
    cJSON_AddStringToObject(b, "token_type", "Bearer");
    cJSON_AddNumberToObject(b, "expires_in", ttl_s);
    return json(status, b);
}

std::optional<Response> locked_out(const std::string& client, int64_t now) {
    const auto it = g_lockouts.find(client);
    if (it == g_lockouts.end() || now >= it->second.until_us) return std::nullopt;
    Response r = error(429, "too_many_attempts");
    r.headers.emplace_back("Retry-After", std::to_string((it->second.until_us - now) / US_PER_S + 1));
    return r;
}

// Room for one more client in g_lockouts: the forgotten ones go, and if it is still full, the one free soonest.
void make_room(int64_t now) {
    std::erase_if(g_lockouts, [now](const auto& e) { return now - e.second.last_us >= LOCKOUT_FORGET_US; });
    if (g_lockouts.size() < core::MAX_LOCKOUTS) return;
    g_lockouts.erase(std::min_element(g_lockouts.begin(), g_lockouts.end(),
                                      [](const auto& a, const auto& b) { return a.second.until_us < b.second.until_us; }));
}

void count_failure(const std::string& client, int64_t now) {
    auto it = g_lockouts.find(client);
    if (it == g_lockouts.end()) {
        if (g_lockouts.size() >= core::MAX_LOCKOUTS) make_room(now);
        it = g_lockouts.emplace(client, Lockout{}).first;
    } else if (now - it->second.last_us >= LOCKOUT_FORGET_US) {
        it->second.failures = 0;
    }
    Lockout& l = it->second;
    l.failures = std::min(l.failures + 1, 16);
    l.last_us = now;
    const int wait_s = std::min(1 << std::min(l.failures - 1, 5), LOCKOUT_MAX_S);
    l.until_us = now + wait_s * US_PER_S;
    LOGW(TAG, "failed login from %s (%d in a row), locked for %d s", client.empty() ? "?" : client.c_str(), l.failures, wait_s);
}

Response busy() {
    Response r = error(503, "busy");
    r.headers.emplace_back("Retry-After", "1");
    return r;
}

// Logins wait here and are hashed one at a time, so that a failure locks out the ones from its client behind it, as when every login
// was checked on the spot: guesses hashed side by side would all be answered before the first failure was known. There is only
// one hashing thread, so this costs no speed.
struct QueuedLogin {
    std::string username, password;
    int ttl_s;
    std::string client;
    Reply reply;
};
std::deque<QueuedLogin> g_logins;
bool g_login_hashing = false;

void next_login() {
    while (!g_login_hashing && !g_logins.empty()) {
        QueuedLogin l = std::move(g_logins.front());
        g_logins.pop_front();
        if (auto r = locked_out(l.client, core::now_us())) {
            l.reply(std::move(*r));
            continue;
        }
        const int ttl_s = l.ttl_s;
        Reply reply = l.reply;
        auto done = [reply, ttl_s, client = l.client](const core::Account* account) {
            g_login_hashing = false;
            if (!account) {
                count_failure(client, core::now_us());
                reply(error(401, "invalid_credentials"));
            } else {
                g_lockouts.erase(client);
                reply(new_session(200, *account, ttl_s, client));  // as the account is spelt, whatever the case typed
            }
            next_login();
        };
        g_login_hashing = core::g_accounts.check_async(l.username, l.password, std::move(done));
        std::fill(l.password.begin(), l.password.end(), '\0');
        if (!g_login_hashing) l.reply(busy());  // the hashing thread is full of registrations
    }
}

// Answered once the password is hashed, on the hashing thread (core/hasher.hpp).
void login(const Request& req, Reply reply) {
    std::string client(req.client);
    if (auto r = locked_out(client, core::now_us())) return reply(std::move(*r));
    Credentials c;
    if (auto r = read_credentials(req, c)) return reply(std::move(*r));
    if (g_logins.size() >= core::MAX_PENDING_HASHES) return reply(busy());
    g_logins.push_back({c.username, c.password, c.ttl_s, std::move(client), std::move(reply)});
    next_login();
}

// Answered once the password is hashed, like a login. The name is taken from the start, so a second registration of it is refused.
void register_account(const Request& req, Reply reply) {
    Credentials c;
    if (auto r = read_credentials(req, c)) return reply(std::move(*r));
    const int ttl_s = c.ttl_s;
    using Added = core::AccountStore::Added;
    auto done = [reply, ttl_s, client = std::string(req.client)](const core::Account& account) {
        LOGI(TAG, "account %s registered (%u in all), from %s", account.username, unsigned(core::g_accounts.count()),
             client.empty() ? "?" : client.c_str());
        reply(new_session(201, account, ttl_s, client));
    };
    switch (core::g_accounts.add_async(c.username, c.password, std::move(done))) {
        case Added::ok: return;
        case Added::invalid_username: return reply(error(400, "invalid_username"));
        case Added::invalid_password: return reply(error(400, "invalid_password"));
        case Added::taken: return reply(error(409, "username_taken"));
        case Added::full: return reply(error(503, "too_many_accounts"));
        case Added::busy: return reply(busy());
    }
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

// A route answers with handler, at once, or with later, which calls reply itself, now or once its work is done.
struct Route {
    const char* method;
    const char* path;
    Response (*handler)(const Request&);
    void (*later)(const Request&, Reply);
};
constexpr Route ROUTES[] = {
    {"GET", "/api/health", health, nullptr},     {"POST", "/api/login", nullptr, login},
    {"GET", "/api/session", session, nullptr},   {"POST", "/api/logout", logout, nullptr},
    {"POST", "/api/register", nullptr, register_account}, {"GET", "/", page, nullptr},
};

}  // namespace

const char* Response::status_line() const {
    switch (status) {
        case 200: return "200 OK";
        case 201: return "201 Created";
        case 400: return "400 Bad Request";
        case 401: return "401 Unauthorized";
        case 404: return "404 Not Found";
        case 405: return "405 Method Not Allowed";
        case 409: return "409 Conflict";
        case 413: return "413 Content Too Large";
        case 429: return "429 Too Many Requests";
        case 503: return "503 Service Unavailable";
        default: return "500 Internal Server Error";
    }
}

void start(Config config) {
    g_config = std::move(config);
    core::hasher::start();
    using Added = core::AccountStore::Added;
    if (!g_config.username.empty() && core::g_accounts.add_configured(g_config.username, g_config.password) != Added::ok)
        LOGE(TAG, "the configured account cannot be added: its username must be 1 to %u characters, with a password",
             unsigned(core::USERNAME_MAX));
}

void handle(const Request& req, Reply reply) {
    const std::string_view path = req.path.substr(0, req.path.find('?'));
    bool path_known = false;
    for (const Route& r : ROUTES) {
        if (path != r.path) continue;
        path_known = true;
        if (req.method != r.method) continue;
        if (r.later) return r.later(req, std::move(reply));
        return reply(r.handler(req));
    }
    reply(path_known ? error(405, "method_not_allowed") : error(404, "not_found"));
}

}  // namespace api
