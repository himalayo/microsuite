// The hotel as a Linux server: hotel_core on uWebSockets, with the same endpoints as the board. Configured by environment variables:
//   HOTEL_API_USERNAME, HOTEL_API_PASSWORD   the account /api/login accepts (required)
//   HOTEL_PORT                               HTTP and WebSocket port, default 8080
//   HOTEL_BIND                               address to listen on, default every interface
//   HOTEL_TLS_CERT, HOTEL_TLS_KEY            a PEM certificate chain (the server's certificate first) and its private key, not
//                                            encrypted: the port serves https and wss instead of http and ws, TLS 1.2 or later.
//                                            Replaced files are loaded within a second, without a restart (tls.hpp)
//   HOTEL_TRUSTED_PROXIES                    reverse proxies whose X-Forwarded-For is believed, as addresses or ranges separated by
//                                            commas ("127.0.0.1, 10.0.0.0/8, ::1"). A request from one is taken to come from the
//                                            client the header names (core/address.hpp): what is limited per client (the login
//                                            lockout) is then the client's. Default none: every request comes from its peer
//   HOTEL_RCON_SOCKET                        RCON on a Unix socket at this path, off unless set (rcon.cpp). Made with
//   HOTEL_RCON_SOCKET_MODE                   this mode, in octal, default 0600: only this user may connect; 0660 lets its group in
//   HOTEL_RCON_SECRET                        RCON's secret, at least 16 characters. When set, a socket's client must give it first;
//                                            without it, RCON over TCP is refused
//   HOTEL_RCON_PORT                          RCON over TCP on 127.0.0.1, off unless set; only with HOTEL_RCON_SECRET, since anyone on
//                                            this machine can connect to it
//   REDIS_HOST, REDIS_PORT, REDIS_PASSWORD   the Redis with the catalog; without REDIS_HOST every query fails
//   PERSIST_REDIS_HOST, _PORT, _PASSWORD     the Redis the hotel is saved in (hotel/persist), by default the catalog's. The hotel
//                                            loads it before it listens, and waits while it cannot be read
//   HOTEL_PERSIST                            0: save nothing, start empty every time (the benchmarks). Default 1
//   HOTEL_PERSIST_PREFIX                     the saved keys' prefix, default "hotel:"
//   HOTEL_REGISTRATIONS_PER_HOUR             accounts one client may register an hour (its /64 for IPv6); 0 for no limit, for
//                                            a test server whose users all register from one address. Default 3
//   HOTEL_THREADS                            network threads, 1 to 64; default one fewer than the CPUs, at most 4. The game itself
//                                            runs on one more, the main thread (server.hpp)
// RCON lines are also read from stdin, with replies on stdout. Logs go to stderr.
//
// Without HOTEL_TLS_CERT, as on the board, passwords and tokens cross the network unencrypted: set it, or put the server behind a
// TLS proxy, for anything but a trusted network.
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
#include "core/address.hpp"
#include "core/wipe.hpp"
#include "commands.hpp"
#include "rcon/commands.hpp"
#include "staff.hpp"
#include "hotel/hotel.hpp"
#include "libusockets.h"
#include "platform/platform.hpp"
#include "server.hpp"
#include "tls.hpp"

namespace {

const char* TAG = "hotel_server";
std::vector<core::Network> g_trusted_proxies;  // set before any network thread starts, only read after

std::string env(const char* name, const char* fallback = "") {
    const char* v = std::getenv(name);
    return v ? v : fallback;
}

int env_int(const char* name, int fallback) {
    const std::string v = env(name);
    return v.empty() ? fallback : std::atoi(v.c_str());
}

// ---- HTTP ----

// The client a request came from: its peer, or, from a trusted proxy, whom its X-Forwarded-For names.
template <bool SSL>
std::string client_of(uWS::HttpResponse<SSL>* res, uWS::HttpRequest* req) {
    const std::string_view raw = res->getRemoteAddress();
    const auto peer = core::address_from_bytes(std::span(reinterpret_cast<const uint8_t*>(raw.data()), raw.size()));
    if (!peer) return "";
    if (g_trusted_proxies.empty()) return core::to_string(*peer);
    return core::to_string(core::client_address(*peer, req->getHeader("x-forwarded-for"), g_trusted_proxies));
}

// Everything below that touches uWebSockets is a template on SSL: the process serves either http and ws or https and wss.
template <bool SSL>
void respond(uWS::HttpResponse<SSL>* res, const api::Response& r) {
    res->writeStatus(r.status_line());
    res->writeHeader("Content-Type", r.content_type);
    for (const auto& [name, value] : r.headers) res->writeHeader(name, value);
    res->end(r.body, r.close);
}

// A request between uWebSockets, on its network thread, and api::handle, on the game thread. The answer goes back to the network
// thread, and out only while the client is still there, corked, as uWebSockets wants writes from outside its own callbacks.
// aborted is only touched on the network thread.
struct PendingRequest {
    std::string method, path, authorization, body, client;
    size_t content_length = 0;
    bool aborted = false;

    template <bool SSL>
    void handle(uWS::HttpResponse<SSL>* res, const std::shared_ptr<PendingRequest>& self, bool close_after) {
        const int network = server::network_index();
        server::to_game([res, self, close_after, network] {
            api::handle({self->method, self->path, self->authorization, self->content_length, self->body, self->client},
                        [res, self, close_after, network](api::Response r) {
                            server::to_network(network, [res, self, close_after, r = std::move(r)]() mutable {
                                if (self->aborted) return;
                                r.close = r.close || close_after;
                                res->cork([res, &r] { respond(res, r); });
                                core::wipe(r.body);  // a new session's token
                            });
                        });
            // Nothing of the request is used after handle (api/http.hpp): its body (a password) and token go now.
            core::wipe(self->body);
            core::wipe(self->authorization);
        });
    }
};

template <bool SSL>
void http_handler(uWS::HttpResponse<SSL>* res, uWS::HttpRequest* req) {
    auto p = std::make_shared<PendingRequest>();
    p->method = req->getCaseSensitiveMethod();
    p->path = req->getUrl();
    p->authorization = req->getHeader("authorization");
    p->client = client_of(res, req);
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
    p->body.reserve(p->content_length);  // read into one buffer, not copied about as it grows (core::wipe reaches only the last)
    res->onData([res, p](std::string_view chunk, bool last) {
        if (p->body.size() + chunk.size() <= p->content_length) p->body.append(chunk);
        if (last && !p->aborted) p->handle(res, p, false);
    });
}

// ---- WebSockets ----

// Each event goes to the game thread, in the order it happened: one network thread's jobs run there in the order they were posted.
template <bool SSL, class OnMessage>
typename uWS::TemplatedApp<SSL>::template WebSocketBehavior<server::SocketData> behavior(bool (*on_open)(int), OnMessage on_message) {
    using Ws = uWS::WebSocket<SSL, true, server::SocketData>;
    typename uWS::TemplatedApp<SSL>::template WebSocketBehavior<server::SocketData> b;
    b.maxPayloadLength = 16 * 1024;  // longer than either endpoint accepts, so they can refuse it themselves
    b.maxBackpressure = 1024 * 1024;
    b.idleTimeout = 120;
    b.open = [on_open](Ws* ws) {
        const int id = server::add_socket(ws);
        server::to_game([on_open, id] {
            if (!on_open(id)) server::close_socket(id, 1013);  // try again later: the table is full
        });
    };
    b.message = [on_message](Ws* ws, std::string_view msg, uWS::OpCode op) {
        server::to_game([on_message, id = ws->getUserData()->id, msg = std::string(msg), op] {
            if (!on_message(id, msg, op)) server::close_socket(id, 1008);
        });
    };
    b.close = [](Ws* ws, int, std::string_view) {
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
template <bool SSL>
void serve(uWS::TemplatedApp<SSL>& app, const std::string& bind, int port, std::promise<bool>& listening) {
    bool ok = !app.constructorFailed();
    if (ok) {
        if constexpr (SSL) tls::attach(app.getNativeHandle());
        app.template ws<server::SocketData>("/ws", behavior<SSL>(ws::on_open, json_ws_message))
            .template ws<server::SocketData>("/hotel", behavior<SSL>(app::hotel_open, hotel_message))
            .any("/*", http_handler<SSL>)
            .listen(bind, port, [&](us_listen_socket_t* s) { ok = s != nullptr; });
    }
    listening.set_value(ok);
    if (ok) app.run();
}

void network_thread(int index, std::string bind, int port, tls::Files files, std::promise<bool> listening) {
    server::init_network_thread(index);
    if (files.cert.empty()) {
        uWS::App app;
        serve(app, bind, port, listening);
    } else {
        uWS::SSLApp app({.key_file_name = files.key.c_str(), .cert_file_name = files.cert.c_str()});
        serve(app, bind, port, listening);
    }
}

}  // namespace

int main() {
    std::signal(SIGPIPE, SIG_IGN);  // a peer that closes mid-write is an error return, not a reason to exit
    const int cpus = int(std::thread::hardware_concurrency());
    const int threads = std::clamp(env_int("HOTEL_THREADS", std::clamp(cpus - 1, 1, 4)), 1, server::MAX_NETWORK_THREADS);
    server::init_game_thread(threads);

    app::Config config;
    config.api = {env("HOTEL_API_USERNAME"), env("HOTEL_API_PASSWORD"), env_int("HOTEL_REGISTRATIONS_PER_HOUR", 3)};
    if (config.api.username.empty() || config.api.password.empty()) {
        std::fprintf(stderr, "set HOTEL_API_USERNAME and HOTEL_API_PASSWORD\n");
        return 2;
    }
    const tls::Files files{env("HOTEL_TLS_CERT"), env("HOTEL_TLS_KEY")};
    if (files.cert.empty() != files.key.empty()) {
        std::fprintf(stderr, "set both HOTEL_TLS_CERT and HOTEL_TLS_KEY, or neither\n");
        return 2;
    }
    if (!files.cert.empty() && !tls::start(files, threads)) return 2;
    std::string bad;
    const auto trusted = core::parse_networks(env("HOTEL_TRUSTED_PROXIES"), &bad);
    if (!trusted) {
        std::fprintf(stderr, "HOTEL_TRUSTED_PROXIES: '%s' is not an address or a range\n", bad.c_str());
        return 2;
    }
    g_trusted_proxies = *trusted;
    server::RconConfig rcon{.socket_path = env("HOTEL_RCON_SOCKET"), .tcp_port = env_int("HOTEL_RCON_PORT", 0),
                            .secret = env("HOTEL_RCON_SECRET")};
    if (const std::string mode = env("HOTEL_RCON_SOCKET_MODE"); !mode.empty()) {
        char* end = nullptr;
        const unsigned long m = std::strtoul(mode.c_str(), &end, 8);
        if (*end != '\0' || m > 0777) {
            std::fprintf(stderr, "HOTEL_RCON_SOCKET_MODE: '%s' is not a mode in octal, such as 0600\n", mode.c_str());
            return 2;
        }
        rcon.socket_mode = mode_t(m);
    }
    if (!rcon.secret.empty() && rcon.secret.size() < 16) {
        std::fprintf(stderr, "HOTEL_RCON_SECRET: at least 16 characters\n");
        return 2;
    }
    if (rcon.tcp_port > 0 && rcon.secret.empty()) {
        std::fprintf(stderr, "HOTEL_RCON_PORT needs HOTEL_RCON_SECRET: anyone on this machine can connect to it (or use HOTEL_RCON_SOCKET)\n");
        return 2;
    }
    if (!g_trusted_proxies.empty()) LOGI(TAG, "X-Forwarded-For believed from %s", env("HOTEL_TRUSTED_PROXIES").c_str());
    config.redis = {env("REDIS_HOST"), env_int("REDIS_PORT", 6379), env("REDIS_PASSWORD")};
    if (env("HOTEL_PERSIST", "1") != "0") {
        config.persist = {env("PERSIST_REDIS_HOST", config.redis.host.c_str()),
                          env_int("PERSIST_REDIS_PORT", config.redis.port),
                          env("PERSIST_REDIS_PASSWORD", config.redis.password.c_str())};
        config.persist_prefix = env("HOTEL_PERSIST_PREFIX", "hotel:");
        if (config.persist.host.empty()) LOGW(TAG, "no Redis: nothing is saved");
    }
    // The chat commands, the members' and the staff's, and RCON: clients of the hotel's API, in this process.
    config.clients = [](hotel::api::Api& api) {
        static const std::unique_ptr<commands::Commands> chat_commands = commands::start(api);
        static const std::unique_ptr<commands::Commands> staff_commands = staff::start(api);  // registered after the members'
        static const rcon::Client rcon_client(api);  // RCON's messages that go through the API
    };
    // Listening, and RCON, once the hotel is loaded: a connection or a command before that could find it half loaded.
    app::start(std::move(config), [threads, files, rcon] {
        const int port = env_int("HOTEL_PORT", 8080);
        const std::string bind = env("HOTEL_BIND");
        for (int i = 0; i < threads; i++) {
            std::promise<bool> listening;
            std::future<bool> ok = listening.get_future();
            std::thread(network_thread, i, bind, port, files, std::move(listening)).detach();
            if (!ok.get()) {
                std::fprintf(stderr, "cannot listen on port %d%s\n", port, files.cert.empty() ? "" : ", or load its certificate");
                std::exit(1);
            }
        }
        if (!server::start_rcon(rcon)) std::exit(1);
        LOGI(TAG, "READY %s://%s:%d/ (%d network threads)", files.cert.empty() ? "http" : "https", bind.empty() ? "0.0.0.0" : bind.c_str(),
             port, threads);
    });

    us_timer_t* timer = us_create_timer(reinterpret_cast<us_loop_t*>(uWS::Loop::get()), 0, 0);
    us_timer_set(
        timer,
        [](us_timer_t*) {
            app::housekeeping();
            tls::watch();
        },
        1000, 1000);
    us_timer_t* room_timer = us_create_timer(reinterpret_cast<us_loop_t*>(uWS::Loop::get()), 0, 0);
    us_timer_set(room_timer, [](us_timer_t*) { app::room_tick(); }, 500, 500);
    us_timer_t* wired_timer = us_create_timer(reinterpret_cast<us_loop_t*>(uWS::Loop::get()), 0, 0);
    us_timer_set(wired_timer, [](us_timer_t*) { app::wired_tick(); }, 50, 50);

    server::run_game_loop();
}
