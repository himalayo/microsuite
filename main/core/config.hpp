// Settings shared by every protocol. Protocol-specific limits live in their own module.
#pragma once

#include <cstddef>
#include <cstdint>

namespace core {

constexpr int64_t US_PER_S = 1000000;
constexpr int SESSION_TTL_S = 900;                    // default and maximum session lifetime
constexpr int SESSION_TTL_MIN_S = 5;                  // shortest lifetime a client may request
constexpr size_t MAX_SESSIONS = 8;
constexpr size_t MAX_SOCKETS = 7;                     // httpd max_open_sockets, shared by every endpoint
constexpr int64_t AUTH_TIMEOUT_US = 5 * US_PER_S;     // a new WebSocket must authenticate within this

}  // namespace core
