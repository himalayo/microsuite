// Binary WebSocket at /hotel: one packet per binary frame, [int32 length of the rest][int16 header][body], big-endian.
// The client logs in with a SECURE_LOGIN packet carrying a token from POST /api/login. Anything wrong with a frame closes the connection,
// without a message. A user has at most one connection: a new login replaces the old one.
#pragma once

#include <cstdint>

#include "hotel/connection.hpp"
#include "hotel/users.hpp"

namespace hotel {

class Composer;

void start();  // registers /hotel on core::g_server
void on_socket_closed(int fd);
void housekeeping(int64_t now_us);  // once a second: authentication timeouts

// Queues one packet for the connection; the server task sends it, so this may be called from any task. The packet is serialized
// immediately, so the composer can be a temporary. Packets queued for a connection go out in order. Dropped silently when the
// connection has closed by then; on a send error the connection is closed. False when the packet does not fit or the queue is full.
bool send(Connection& c, const Composer& packet);

// Sends one packet to every logged-in connection.
void broadcast(const Composer& packet);

// The user's open connection, or nullptr when they have none.
Connection* connection_of(const User& u);

// Closes the connection. The user goes offline once its socket has closed, unless they have logged in again.
void disconnect(Connection& c);

}  // namespace hotel
