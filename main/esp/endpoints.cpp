#include "esp/endpoints.hpp"

#include <sys/socket.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "api/http.hpp"
#include "api/json_ws.hpp"
#include "esp/server.hpp"
#include "app.hpp"
#include "core/address.hpp"
#include "core/wipe.hpp"
#include "hotel/hotel.hpp"

namespace esp {

namespace {

// ---- HTTP ----

std::string header(httpd_req_t* req, const char* name) {
    std::string value;
    const size_t len = httpd_req_get_hdr_value_len(req, name);
    if (len == 0) return value;
    value.resize(len + 1);
    if (httpd_req_get_hdr_value_str(req, name, value.data(), value.size()) != ESP_OK) return {};
    value.resize(len);
    return value;
}

const char* method_name(int method) {
    switch (method) {
        case HTTP_GET: return "GET";
        case HTTP_POST: return "POST";
        case HTTP_PUT: return "PUT";
        case HTTP_DELETE: return "DELETE";
        default: return "OTHER";
    }
}

esp_err_t send_response(httpd_req_t* req, const api::Response& r) {
    httpd_resp_set_status(req, r.status_line());
    httpd_resp_set_type(req, r.content_type.c_str());
    for (const auto& [name, value] : r.headers) httpd_resp_set_hdr(req, name.c_str(), value.c_str());  // kept until sent
    return httpd_resp_send(req, r.body.data(), r.body.size());
}

// The other end of req's connection, as text; empty if it cannot be told. The board is never behind a proxy it should believe.
std::string client_of(httpd_req_t* req) {
    sockaddr_storage peer{};
    socklen_t size = sizeof peer;
    if (getpeername(httpd_req_to_sockfd(req), reinterpret_cast<sockaddr*>(&peer), &size) != 0) return "";
    std::optional<core::Address> a;
    if (peer.ss_family == AF_INET) {
        const auto& v4 = reinterpret_cast<const sockaddr_in&>(peer);
        a = core::address_from_bytes(std::span(reinterpret_cast<const uint8_t*>(&v4.sin_addr), 4));
    } else if (peer.ss_family == AF_INET6) {
        const auto& v6 = reinterpret_cast<const sockaddr_in6&>(peer);
        a = core::address_from_bytes(std::span(reinterpret_cast<const uint8_t*>(&v6.sin6_addr), 16));
    }
    return a ? core::to_string(*a) : "";
}

// A request between esp_http_server and api::handle's reply. A reply during the handler answers req; one after it answers the
// asynchronous copy the handler made, which holds the socket until it is completed.
struct Pending {
    httpd_req_t* req;
    bool in_handler = true;
    bool replied = false;
    esp_err_t result = ESP_OK;  // what the handler returns when the reply came during it
};

esp_err_t http_handler(httpd_req_t* req) {
    std::string authorization = header(req, "Authorization");  // wiped after handle, as the body
    std::string body;
    if (req->content_len > 0 && req->content_len < api::MAX_BODY) {  // longer bodies are refused unread
        body.resize(req->content_len);
        size_t got = 0;
        while (got < body.size()) {
            const int r = httpd_req_recv(req, body.data() + got, body.size() - got);
            if (r <= 0) break;
            got += r;
        }
        body.resize(got);
    }
    auto p = std::make_shared<Pending>(Pending{req});
    const std::string client = client_of(req);
    api::handle({method_name(req->method), req->uri, authorization, req->content_len, body, client}, [p](api::Response r) {
        p->replied = true;
        if (!p->req) return;  // the async copy could not be made: the connection is already closed
        const esp_err_t err = send_response(p->req, r);
        core::wipe(r.body);  // a new session's token
        if (p->in_handler) {
            p->result = r.close ? ESP_FAIL : err;  // ESP_FAIL closes the socket
            return;
        }
        if (r.close || err != ESP_OK) httpd_sess_trigger_close(g_server, httpd_req_to_sockfd(p->req));
        httpd_req_async_handler_complete(p->req);
    });
    p->in_handler = false;
    // Nothing of the request is used after handle (api/http.hpp): its body (a password) and token go now.
    core::wipe(body);
    core::wipe(authorization);
    if (p->replied) return p->result;
    // To be answered later, on this same task: replies run on the game thread, which is this one, so none can come before this.
    httpd_req_t* copy = nullptr;
    if (httpd_req_async_handler_begin(req, &copy) != ESP_OK) {
        p->req = nullptr;
        return ESP_FAIL;
    }
    p->req = copy;
    return ESP_OK;
}

esp_err_t not_found_handler(httpd_req_t* req, httpd_err_code_t) { return http_handler(req); }

// ---- /ws ----

esp_err_t json_ws_handler(httpd_req_t* req) {
    const int fd = httpd_req_to_sockfd(req);
    if (req->method == HTTP_GET) return ws::on_open(fd) ? ESP_OK : ESP_FAIL;  // the handshake has just completed

    httpd_ws_frame_t frame{};
    esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);  // length and type only
    if (err != ESP_OK) return err;
    if (frame.type != HTTPD_WS_TYPE_TEXT || !frame.final || frame.len == 0 || frame.len > ws::MAX_FRAME) {
        ws_discard_payload(req, frame);
        ws::on_unsupported_frame(fd);
        return ESP_FAIL;
    }
    char buf[ws::MAX_FRAME];
    frame.payload = reinterpret_cast<uint8_t*>(buf);
    err = httpd_ws_recv_frame(req, &frame, sizeof buf);
    if (err != ESP_OK) return err;
    return ws::on_message(fd, std::string_view(buf, frame.len)) ? ESP_OK : ESP_FAIL;
}

// ---- /hotel ----

esp_err_t hotel_handler(httpd_req_t* req) {
    const int fd = httpd_req_to_sockfd(req);
    if (req->method == HTTP_GET) return app::hotel_open(fd) ? ESP_OK : ESP_FAIL;

    httpd_ws_frame_t frame{};
    esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);
    if (err != ESP_OK) return err;
    if (frame.type != HTTPD_WS_TYPE_BINARY || !frame.final || frame.len == 0 || frame.len > hotel::MAX_IN_PACKET) {
        ws_discard_payload(req, frame);
        return ESP_FAIL;
    }
    static uint8_t buf[hotel::MAX_IN_PACKET];  // only the server task uses it
    frame.payload = buf;
    err = httpd_ws_recv_frame(req, &frame, sizeof buf);
    if (err != ESP_OK) return err;
    return app::hotel_message(fd, std::span<const uint8_t>(buf, frame.len)) ? ESP_OK : ESP_FAIL;
}

}  // namespace

void start_endpoints() {
    register_uri("/", HTTP_GET, http_handler);
    register_uri("/api/health", HTTP_GET, http_handler);
    register_uri("/api/login", HTTP_POST, http_handler);
    register_uri("/api/session", HTTP_GET, http_handler);
    register_uri("/api/logout", HTTP_POST, http_handler);
    register_uri("/api/register", HTTP_POST, http_handler);
    httpd_register_err_handler(g_server, HTTPD_404_NOT_FOUND, not_found_handler);
    register_uri("/ws", HTTP_GET, json_ws_handler, true);
    register_uri("/hotel", HTTP_GET, hotel_handler, true);
    start_heap_probes();
}

}  // namespace esp
