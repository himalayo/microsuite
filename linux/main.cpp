// The hotel as a Linux server: hotel_core on uWebSockets, with the same endpoints as the board. Configured by environment variables:
//   HOTEL_API_USERNAME, HOTEL_API_PASSWORD   the account /api/login accepts (required)
//   HOTEL_PORT                               HTTP and WebSocket port, default 8080
//   HOTEL_BIND                               address to listen on, default every interface
//   HOTEL_RCON_PORT                          RCON over TCP on 127.0.0.1, off unless set. It has no authentication, like the board's
//                                            serial port: anyone who can open a socket on this machine can use it
//   REDIS_HOST, REDIS_PORT, REDIS_PASSWORD   the Redis with the catalog; without REDIS_HOST every query fails
//   PERSIST_REDIS_HOST, _PORT, _PASSWORD     the Redis the hotel is saved in (hotel/persist), by default the catalog's. The hotel
//                                            loads it before it listens, and waits while it cannot be read
//   HOTEL_PERSIST                            0: save nothing, start empty every time (the benchmarks). Default 1
//   HOTEL_PERSIST_PREFIX                     the saved keys' prefix, default "hotel:"
//   HOTEL_THREADS                            network threads, 1 to 64; default one fewer than the CPUs, at most 4. The game itself
//                                            runs on one more, the main thread (server.hpp)
// RCON lines are also read from stdin, with replies on stdout. Logs go to stderr.
//
// PoC limitation, as on the board: plain HTTP and ws. Passwords and tokens cross the network unencrypted. Put it behind a TLS proxy
// for anything but a trusted network.
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "App.h"
#include "api/json_ws.hpp"
#include "app.hpp"
#include "commands.hpp"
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

// A request between uWebSockets, on its network thread, and api::handle, on the game thread. The answer goes back to the network
// thread, and out only while the client is still there, corked, as uWebSockets wants writes from outside its own callbacks.
// aborted is only touched on the network thread.
struct PendingRequest {
    std::string method, path, authorization, body;
    size_t content_length = 0;
    bool aborted = false;

    void handle(uWS::HttpResponse<false>* res, const std::shared_ptr<PendingRequest>& self, bool close_after) {
        const int network = server::network_index();
        server::to_game([res, self, close_after, network] {
            api::handle({self->method, self->path, self->authorization, self->content_length, self->body},
                        [res, self, close_after, network](api::Response r) {
                            server::to_network(network, [res, self, close_after, r = std::move(r)]() mutable {
                                if (self->aborted) return;
                                r.close = r.close || close_after;
                                res->cork([res, &r] { respond(res, r); });
                            });
                        });
        });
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

// Each event goes to the game thread, in the order it happened: one network thread's jobs run there in the order they were posted.
template <class OnMessage>
uWS::App::WebSocketBehavior<server::SocketData> behavior(bool (*on_open)(int), OnMessage on_message) {
    uWS::App::WebSocketBehavior<server::SocketData> b;
    b.maxPayloadLength = 16 * 1024;  // longer than either endpoint accepts, so they can refuse it themselves
    b.maxBackpressure = 1024 * 1024;
    b.idleTimeout = 120;
    b.open = [on_open](server::Socket* ws) {
        const int id = server::add_socket(ws);
        server::to_game([on_open, id] {
            if (!on_open(id)) server::close_socket(id, 1013);  // try again later: the table is full
        });
    };
    b.message = [on_message](server::Socket* ws, std::string_view msg, uWS::OpCode op) {
        server::to_game([on_message, id = ws->getUserData()->id, msg = std::string(msg), op] {
            if (!on_message(id, msg, op)) server::close_socket(id, 1008);
        });
    };
    b.close = [](server::Socket* ws, int, std::string_view) {
        const int id = ws->getUserData()->id;
        server::remove_socket(id);
        server::to_game([id] { app::on_closed(id); });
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

// One network thread: an App of its own on the shared port, run until the process ends. listening says whether it could listen.
void network_thread(int index, std::string bind, int port, std::promise<bool> listening) {
    server::init_network_thread(index);
    bool ok = false;
    uWS::App app;
    app.ws<server::SocketData>("/ws", behavior(ws::on_open, json_ws_message))
        .ws<server::SocketData>("/hotel", behavior(app::hotel_open, hotel_message))
        .any("/*", http_handler)
        .listen(bind, port, [&](us_listen_socket_t* s) { ok = s != nullptr; });
    listening.set_value(ok);
    if (ok) app.run();
}

}  // namespace

int main() {
    std::signal(SIGPIPE, SIG_IGN);  // a peer that closes mid-write is an error return, not a reason to exit
    const int cpus = int(std::thread::hardware_concurrency());
    const int threads = std::clamp(env_int("HOTEL_THREADS", std::clamp(cpus - 1, 1, 4)), 1, server::MAX_NETWORK_THREADS);
    server::init_game_thread(threads);

    app::Config config;
    config.api = {env("HOTEL_API_USERNAME"), env("HOTEL_API_PASSWORD")};
    if (config.api.username.empty() || config.api.password.empty()) {
        std::fprintf(stderr, "set HOTEL_API_USERNAME and HOTEL_API_PASSWORD\n");
        return 2;
    }
    config.redis = {env("REDIS_HOST"), env_int("REDIS_PORT", 6379), env("REDIS_PASSWORD")};
    if (env("HOTEL_PERSIST", "1") != "0") {
        config.persist = {env("PERSIST_REDIS_HOST", config.redis.host.c_str()),
                          env_int("PERSIST_REDIS_PORT", config.redis.port),
                          env("PERSIST_REDIS_PASSWORD", config.redis.password.c_str())};
        config.persist_prefix = env("HOTEL_PERSIST_PREFIX", "hotel:");
        if (config.persist.host.empty()) LOGW(TAG, "no Redis: nothing is saved");
    }
    // The chat commands: a client of the hotel's API, in this process.
    config.clients = [](hotel::api::Api& api) { static const std::unique_ptr<commands::Commands> chat_commands = commands::start(api); };
    // Listening, and RCON, once the hotel is loaded: a connection or a command before that could find it half loaded.
    app::start(std::move(config), [threads] {
        const int port = env_int("HOTEL_PORT", 8080);
        const std::string bind = env("HOTEL_BIND");
        for (int i = 0; i < threads; i++) {
            std::promise<bool> listening;
            std::future<bool> ok = listening.get_future();
            std::thread(network_thread, i, bind, port, std::move(listening)).detach();
            if (!ok.get()) {
                std::fprintf(stderr, "cannot listen on port %d\n", port);
                std::exit(1);
            }
        }
        server::start_rcon(env_int("HOTEL_RCON_PORT", 0));
        LOGI(TAG, "READY http://%s:%d/ (%d network threads)", bind.empty() ? "0.0.0.0" : bind.c_str(), port, threads);
    });

    us_timer_t* timer = us_create_timer(reinterpret_cast<us_loop_t*>(uWS::Loop::get()), 0, 0);
    us_timer_set(timer, [](us_timer_t*) { app::housekeeping(); }, 1000, 1000);
    us_timer_t* room_timer = us_create_timer(reinterpret_cast<us_loop_t*>(uWS::Loop::get()), 0, 0);
    us_timer_set(room_timer, [](us_timer_t*) { app::room_tick(); }, 500, 500);

    server::run_game_loop();
}
