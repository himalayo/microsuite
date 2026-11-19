// WebSocket connections. Each protocol keeps its own ClientTable, so protocols never see each other's clients.
#pragma once

#include <array>
#include <cstdint>

#include "core/config.hpp"

namespace core {

struct Client {
    int fd = -1;
    bool authed = false;
    bool closing = false;
    uint32_t session_id = 0;
    int64_t auth_deadline_us = 0;
};

class ClientTable {
public:
    Client* find(int fd);
    Client* add(int fd);        // nullptr when full; the client must then authenticate within AUTH_TIMEOUT_US
    void forget(int fd);        // the socket has closed
    int authed_count() const;

    auto begin() { return slots_.begin(); }
    auto end() { return slots_.end(); }

private:
    std::array<Client, MAX_SOCKETS> slots_{};
};

// Asks the server to close the connection. The client stays in its table until the socket has closed.
void client_close(Client& c);

}  // namespace core
