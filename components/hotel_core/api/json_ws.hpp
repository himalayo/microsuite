// JSON WebSocket at /ws. A browser cannot set an Authorization header on a WebSocket, and a token in the URL ends up in logs, so the
// token is the first message:
//   client -> {"type":"auth","token":"..."}            server -> {"type":"auth_ok","user":"...","expires_in":n}
//   client -> {"type":"echo","data":"..."}             server -> {"type":"echo","data":"..."}
//   client -> {"type":"broadcast","data":"..."}        every authenticated /ws client -> {"type":"broadcast","from":id,"user":"...","data":"..."}
//   server -> {"type":"tick",...} every 5 s, {"type":"session_ended","reason":"logout"|"expired"}, {"type":"error","error":"..."}
//
// The platform's endpoint calls these on the game thread. The ones returning bool return false when the connection must be closed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ws {

constexpr size_t MAX_FRAME = 512;  // longer messages get on_unsupported_frame

void start();
bool on_open(int conn);
bool on_message(int conn, std::string_view text);  // one complete text message, 1 to MAX_FRAME bytes
bool on_unsupported_frame(int conn);               // binary, empty or too long: sends the error; always false
void on_closed(int conn);
void housekeeping(int64_t now_us);  // once a second: authentication timeouts, and the tick every 5 s

}  // namespace ws
