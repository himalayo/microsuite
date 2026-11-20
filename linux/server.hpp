// Shared by the Linux server's files. Everything here runs on the main thread, which is uWebSockets' event loop and hotel_core's
// game thread.
#pragma once

#include "Loop.h"
#include "WebSocket.h"  // not App.h: it defines a function that is not inline, so only main.cpp may include it

namespace server {

struct SocketData {
    int id;  // hotel_core's connection id; ids are never reused
};
using Socket = uWS::WebSocket<false, true, SocketData>;

void init_platform();  // first thing in main(): the event loop that platform::post hands work to
int add_socket(Socket* s);
void remove_socket(int id);

void start_rcon(int tcp_port);  // stdin, and TCP on 127.0.0.1 when tcp_port > 0

}  // namespace server
