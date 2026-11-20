#include "core/clients.hpp"

#include "platform/platform.hpp"

namespace core {

void client_close(Client& c) {
    if (c.closing) return;
    c.closing = true;
    platform::close_connection(c.fd);
}

}  // namespace core
