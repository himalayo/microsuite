// The hotel protocol: one packet per binary WebSocket message, [int32 length of the rest][int16 header][body], big-endian.
// The client logs in with a SECURE_LOGIN packet carrying a token from POST /api/login. Anything wrong with a message closes the
// connection, without a message. A user has at most one connection: a new login replaces the old one.
//
// The platform's WebSocket endpoint feeds connections in through on_open / on_message / on_closed, on the game thread, and refuses
// on its own text messages, fragmented ones and anything over MAX_IN_PACKET, closing the connection.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "hotel/protocol/connection.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

class Composer;

constexpr size_t MAX_IN_PACKET = 512;  // clients only send small packets
// Outgoing packets are allocated at their exact size, so this is only a ceiling. On the ESP32 the real limit is the largest free
// block of heap (the /ws tick's largest_block), which a packet needs while it waits to be sent.
constexpr size_t MAX_OUT_PACKET = 32 * 1024;

void start();  // listens for ended sessions

// ---- from the platform's endpoint ----
bool on_open(int conn);                                     // the handshake completed; false refuses the connection (table full)
bool on_message(int conn, std::span<const uint8_t> bytes);  // one binary message; false closes the connection
void on_closed(int conn);
void housekeeping(int64_t now_us);  // once a second: authentication timeouts, club periods that run out

// ---- for the game ----

// Queues one packet for the connection, sent later on the game thread. The packet is serialized immediately, so the composer can be
// a temporary. Packets queued for a connection go out in order. Dropped silently when the connection has closed by then; on a send
// error the connection is closed. False when the packet does not fit, there is no memory, or the queue is full.
bool send(Connection& c, const Composer& packet);

// Sends one packet to every logged-in connection.
void broadcast(const Composer& packet);

// The user's open connection, or nullptr when they have none.
Connection* connection_of(const User& u);

// Closes the connection. The user goes offline once its socket has closed, unless they have logged in again.
void disconnect(Connection& c);

}  // namespace hotel
