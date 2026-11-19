#include "core/clients.hpp"

#include <algorithm>

#include "core/clock.hpp"
#include "core/server.hpp"

namespace core {

Client* ClientTable::find(int fd) {
    for (Client& c : slots_)
        if (c.fd == fd) return &c;
    return nullptr;
}

Client* ClientTable::add(int fd) {
    Client* c = find(-1);
    if (c) {
        *c = Client{};
        c->fd = fd;
        c->auth_deadline_us = now_us() + AUTH_TIMEOUT_US;
    }
    return c;
}

void ClientTable::forget(int fd) {
    if (Client* c = find(fd)) *c = Client{};
}

int ClientTable::authed_count() const {
    return std::count_if(slots_.begin(), slots_.end(), [](const Client& c) { return c.fd >= 0 && c.authed && !c.closing; });
}

void client_close(Client& c) {
    if (c.closing) return;
    c.closing = true;
    httpd_sess_trigger_close(g_server, c.fd);
}

}  // namespace core
