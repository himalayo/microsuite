// Shared by the Linux server's files. Two kinds of threads:
//   the game thread   the main thread: hotel_core's game thread, running an event loop of its own with no sockets, only the timers
//                     and the work handed to it (platform::post)
//   network threads   each runs a uWebSockets App listening on the same port (SO_REUSEPORT: the kernel shares the connections out)
//                     and owns its sockets: everything that touches one runs there
// Connection ids carry the index of the thread that owns them, so the game thread knows where to send without a shared table.
// What the game thread sends a connection is queued, and each network thread's queue handed to it once per game loop iteration.
#pragma once

#include <sys/types.h>

#include <string>
#include <variant>

#include "Loop.h"
#include "MoveOnlyFunction.h"
#include "WebSocket.h"  // not App.h: it defines a function that is not inline, so only main.cpp may include it

namespace server {

struct SocketData {
    int id;  // hotel_core's connection id; ids are never reused
};
// A connection over plain ws, or over TLS (wss): every network thread serves one kind, the same for the whole process.
using PlainSocket = uWS::WebSocket<false, true, SocketData>;
using TlsSocket = uWS::WebSocket<true, true, SocketData>;
using Socket = std::variant<PlainSocket*, TlsSocket*>;
using Job = uWS::MoveOnlyFunction<void()>;

constexpr int MAX_NETWORK_THREADS = 64;

// ---- the game thread ----
void init_game_thread(int network_threads);  // first thing in main(), on the main thread: its event loop
void run_game_loop();                        // the main thread's last call
void to_game(Job job);                       // any thread: run job on the game thread
void close_socket(int id, int code);         // game thread: closes it, after whatever was sent to it before

// ---- network threads ----
void init_network_thread(int index);  // first thing on network thread index (0 .. network_threads - 1)
int network_index();                  // on a network thread: its index
void to_network(int index, Job job);  // any thread: run job on that network thread
int add_socket(Socket s);             // on the socket's thread: its new id
void remove_socket(int id);
const Socket* find_socket(int id);  // on the thread that owns id; nullptr once it has closed
int owner_of(int id);         // the index of the network thread that owns id, or -1

// RCON (rcon.cpp): stdin always; a Unix socket and TCP on 127.0.0.1 when asked for. False, logged, if one cannot listen.
struct RconConfig {
    std::string socket_path;  // empty: none
    mode_t socket_mode = 0600;
    int tcp_port = 0;    // 0: none; needs secret
    std::string secret;  // empty: none; when set, every socket client must give it first
};
bool start_rcon(const RconConfig& config);

}  // namespace server
