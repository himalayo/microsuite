// The hotel as a Linux server: hotel_core on uWebSockets, with the same endpoints as the board. Configured by environment variables:
//   HOTEL_API_USERNAME, HOTEL_API_PASSWORD   the account /api/login accepts (required)
//   HOTEL_PORT                               HTTP and WebSocket port, default 8080
//   HOTEL_BIND                               address to listen on, default every interface
//   HOTEL_RCON_PORT                          RCON over TCP on 127.0.0.1, off unless set. It has no authentication, like the board's
//                                            serial port: anyone who can open a socket on this machine can use it
//   REDIS_HOST, REDIS_PORT, REDIS_PASSWORD   the Redis with the catalog; without REDIS_HOST every query fails
// RCON lines are also read from stdin, with replies on stdout. Logs go to stderr.
//
// PoC limitation, as on the board: plain HTTP and ws. Passwords and tokens cross the network unencrypted. Put it behind a TLS proxy
// for anything but a trusted network.
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include "App.h"
#include "api/json_ws.hpp"
#include "app.hpp"
#include "hotel/hotel.hpp"
#include "libusockets.h"
#include "platform/platform.hpp"
#include "server.hpp"

namespace {

const char* TAG = "hotel_server";

std::string env(const char* name, const char* fallback = "") {
    const char* v = std::getenv(name);
    return v ? v : fallback;
}

int env_int(const char* name, int fallback) {
    const std::string v = env(name);
    return v.empty() ? fallback : std::atoi(v.c_str());
}

// ---- HTTP ----

void respond(uWS::HttpResponse<false>* res, const api::Response& r) {
    res->writeStatus(r.status_line());
    res->writeHeader("Content-Type", r.content_type);
    for (const auto& [name, value] : r.headers) res->writeHeader(name, value);
    res->end(r.body, r.close);
}

// A request between uWebSockets and api::handle's reply, which may come after the handler returns: then only while the client is
// still there, and corked, as uWebSockets wants writes from outside its own callbacks.
struct PendingRequest {
    std::string method, path, authorization, body;
    size_t content_length = 0;
    bool aborted = false;
    bool in_handler = true;  // inside a uWebSockets callback, which corks by itself

    void handle(uWS::HttpResponse<false>* res, const std::shared_ptr<PendingRequest>& self, bool close_after) {
        api::handle({method, path, authorization, content_length, body}, [res, self, close_after](api::Response r) {
            if (self->aborted) return;
            r.close = r.close || close_after;
            if (self->in_handler) return respond(res, r);
            res->cork([res, &r] { respond(res, r); });
        });
        in_handler = false;
    }
};

void http_handler(uWS::HttpResponse<false>* res, uWS::HttpRequest* req) {
    auto p = std::make_shared<PendingRequest>();
    p->method = req->getCaseSensitiveMethod();
    p->path = req->getUrl();
    p->authorization = req->getHeader("authorization");
    const std::string length(req->getHeader("content-length"));
    if (!length.empty()) {
        char* end = nullptr;
        const unsigned long long n = std::strtoull(length.c_str(), &end, 10);
        p->content_length = (*end == '\0') ? static_cast<size_t>(n) : api::MAX_BODY;  // not a number: refused as too long
    }
    res->onAborted([p] { p->aborted = true; });  // also needed by an answer that comes later
    if (p->content_length == 0 || p->content_length >= api::MAX_BODY) {  // nothing to read, or too much to read
        p->handle(res, p, p->content_length >= api::MAX_BODY);
        return;
    }
    res->onData([res, p](std::string_view chunk, bool last) {
        if (p->body.size() + chunk.size() <= p->content_length) p->body.append(chunk);
        if (last && !p->aborted) p->handle(res, p, false);
    });
}

// ---- WebSockets ----

template <class OnMessage>
uWS::App::WebSocketBehavior<server::SocketData> behavior(bool (*on_open)(int), OnMessage on_message) {
    uWS::App::WebSocketBehavior<server::SocketData> b;
    b.maxPayloadLength = 16 * 1024;  // longer than either endpoint accepts, so they can refuse it themselves
    b.maxBackpressure = 1024 * 1024;
    b.idleTimeout = 120;
    b.open = [on_open](server::Socket* ws) {
        if (!on_open(server::add_socket(ws))) ws->end(1013);  // try again later: the table is full
    };
    b.message = [on_message](server::Socket* ws, std::string_view msg, uWS::OpCode op) {
        if (!on_message(ws->getUserData()->id, msg, op)) ws->end(1008);
    };
    b.close = [](server::Socket* ws, int, std::string_view) {
        const int id = ws->getUserData()->id;
        server::remove_socket(id);
        app::on_closed(id);
    };
    return b;
}

bool json_ws_message(int id, std::string_view msg, uWS::OpCode op) {
    if (op != uWS::OpCode::TEXT || msg.empty() || msg.size() > ws::MAX_FRAME) return ws::on_unsupported_frame(id);
    return ws::on_message(id, msg);
}

bool hotel_message(int id, std::string_view msg, uWS::OpCode op) {
    if (op != uWS::OpCode::BINARY || msg.empty() || msg.size() > hotel::MAX_IN_PACKET) return false;
    return app::hotel_message(id, std::span(reinterpret_cast<const uint8_t*>(msg.data()), msg.size()));
}

}  // namespace

int main() {
    std::signal(SIGPIPE, SIG_IGN);  // a peer that closes mid-write is an error return, not a reason to exit
    server::init_platform();

    app::Config config;
    config.api = {env("HOTEL_API_USERNAME"), env("HOTEL_API_PASSWORD")};
    if (config.api.username.empty() || config.api.password.empty()) {
        std::fprintf(stderr, "set HOTEL_API_USERNAME and HOTEL_API_PASSWORD\n");
        return 2;
    }
    config.redis = {env("REDIS_HOST"), env_int("REDIS_PORT", 6379), env("REDIS_PASSWORD")};
    app::start(std::move(config));

    const int port = env_int("HOTEL_PORT", 8080);
    const std::string bind = env("HOTEL_BIND");
    bool listening = false;
    uWS::App app;
    app.ws<server::SocketData>("/ws", behavior(ws::on_open, json_ws_message))
        .ws<server::SocketData>("/hotel", behavior(app::hotel_open, hotel_message))
        .any("/*", http_handler)
        .listen(bind, port, [&](us_listen_socket_t* s) { listening = s != nullptr; });
    if (!listening) {
        std::fprintf(stderr, "cannot listen on port %d\n", port);
        return 1;
    }
    LOGI(TAG, "READY http://%s:%d/", bind.empty() ? "0.0.0.0" : bind.c_str(), port);

    us_timer_t* timer = us_create_timer(reinterpret_cast<us_loop_t*>(uWS::Loop::get()), 0, 0);
    us_timer_set(timer, [](us_timer_t*) { app::housekeeping(); }, 1000, 1000);
    us_timer_t* room_timer = us_create_timer(reinterpret_cast<us_loop_t*>(uWS::Loop::get()), 0, 0);
    us_timer_set(room_timer, [](us_timer_t*) { app::room_tick(); }, 500, 500);

    server::start_rcon(env_int("HOTEL_RCON_PORT", 0));
    app.run();
}
