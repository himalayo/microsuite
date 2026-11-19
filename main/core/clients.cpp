#include "core/clients.hpp"

#include "core/server.hpp"

namespace core {

void client_close(Client& c) {
    if (c.closing) return;
    c.closing = true;
    httpd_sess_trigger_close(g_server, c.fd);
}

}  // namespace core
