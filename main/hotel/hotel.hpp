// Binary WebSocket at /hotel: one packet per binary frame, [int32 length of the rest][int16 header][body], big-endian.
// The client logs in with a SECURE_LOGIN packet carrying a token from POST /api/login. Anything wrong with a frame closes the connection,
// without a message.
#pragma once

#include <cstdint>

#include "core/clients.hpp"

namespace hotel {

class Composer;

void start();                       // registers /hotel on core::g_server
void on_socket_closed(int fd);
void housekeeping(int64_t now_us);  // once a second: authentication timeouts

// Sends one packet. On a send error the connection is closed.
bool send(core::Client& c, const Composer& packet);

}  // namespace hotel
