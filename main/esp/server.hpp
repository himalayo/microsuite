// The HTTP server every endpoint registers on, and small helpers shared by the WebSocket protocols.
#pragma once

#include "esp_http_server.h"

namespace esp {

extern httpd_handle_t g_server;

// Runs the work platform::post has queued (platform_esp.cpp). Server task only.
void run_posted();

void register_uri(const char* uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t*), bool websocket = false);

// Reads and drops a refused frame's payload. Closing a socket with unread data resets the connection, which would also destroy any
// message sent just before it. Larger frames are not worth buffering: those connections are closed without the message.
void ws_discard_payload(httpd_req_t* req, httpd_ws_frame_t& frame);

}  // namespace esp
