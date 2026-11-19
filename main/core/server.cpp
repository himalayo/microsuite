#include "core/server.hpp"

#include <cstdlib>

namespace core {

namespace {
constexpr size_t MAX_WS_DISCARD = 2048;
}

httpd_handle_t g_server = nullptr;

void register_uri(const char* uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t*), bool websocket) {
    httpd_uri_t u{};
    u.uri = uri;
    u.method = method;
    u.handler = handler;
    u.is_websocket = websocket;
    ESP_ERROR_CHECK(httpd_register_uri_handler(g_server, &u));
}

void ws_discard_payload(httpd_req_t* req, httpd_ws_frame_t& frame) {
    if (frame.len == 0 || frame.len > MAX_WS_DISCARD) return;
    auto* payload = static_cast<uint8_t*>(malloc(frame.len));
    if (!payload) return;
    frame.payload = payload;
    httpd_ws_recv_frame(req, &frame, frame.len);
    free(payload);
}

}  // namespace core
