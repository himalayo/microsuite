// WebSocket connections. Each protocol keeps its own ClientTable, so protocols never see each other's clients. A protocol that needs more
// per-connection state derives its own type from Client and uses ClientTable<ThatType>.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "core/clock.hpp"
#include "core/config.hpp"

namespace core {

struct Client {
    int fd = -1;  // the platform's connection id: the socket fd on the ESP32
    bool authed = false;
    bool closing = false;
    uint32_t session_id = 0;
    int64_t auth_deadline_us = 0;
};

template <typename T = Client>
class ClientTable {
public:
    T* find(int fd) {
        for (T& c : slots_)
            if (c.fd == fd) return &c;
        return nullptr;
    }

    // nullptr when full; the client must then authenticate within AUTH_TIMEOUT_US
    T* add(int fd) {
        T* c = find(-1);
        if (c) {
            *c = T{};
            c->fd = fd;
            c->auth_deadline_us = now_us() + AUTH_TIMEOUT_US;
        }
        return c;
    }

    // the socket has closed
    void forget(int fd) {
        if (T* c = find(fd)) *c = T{};
    }

    int authed_count() const {
        return std::count_if(slots_.begin(), slots_.end(), [](const T& c) { return c.fd >= 0 && c.authed && !c.closing; });
    }

    auto begin() { return slots_.begin(); }
    auto end() { return slots_.end(); }

private:
    std::array<T, MAX_SOCKETS> slots_{};
};

// Asks the server to close the connection. The client stays in its table until the socket has closed.
void client_close(Client& c);

}  // namespace core
