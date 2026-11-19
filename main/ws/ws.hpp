// JSON WebSocket at /ws. A browser cannot set an Authorization header on a WebSocket, and a token in the URL ends up in logs, so the
// token is the first message:
//   client -> {"type":"auth","token":"..."}            server -> {"type":"auth_ok","user":"...","expires_in":n}
//   client -> {"type":"echo","data":"..."}             server -> {"type":"echo","data":"..."}
//   client -> {"type":"broadcast","data":"..."}        every authenticated /ws client -> {"type":"broadcast","from":fd,"user":"...","data":"..."}
//   server -> {"type":"tick",...} every 5 s, {"type":"session_ended","reason":"logout"|"expired"}, {"type":"error","error":"..."}
#pragma once

#include <cstdint>

namespace ws {

void start();                       // registers /ws on core::g_server
void on_socket_closed(int fd);
void housekeeping(int64_t now_us);  // once a second: authentication timeouts, and the tick every 5 s

}  // namespace ws
