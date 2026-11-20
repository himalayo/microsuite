#include "hotel/hotel.hpp"

#include <cstdlib>
#include <memory>
#include <new>
#include <span>
#include <vector>

#include "core/led.hpp"
#include "core/server.hpp"
#include "core/sessions.hpp"
#include "esp_http_server.h"
#include "esp_log.h"
#include "hotel/codec.hpp"
#include "hotel/composers.hpp"
#include "hotel/handlers.hpp"

namespace hotel {

namespace {

const char* TAG = "hotel";

constexpr size_t MAX_IN_PACKET = 512;  // clients only send small packets; this buffer is static RAM
// Outgoing packets are allocated at their exact size, so this is only a ceiling. The real limit is the largest free block of heap
// (see the /ws tick's largest_block), which a packet needs while it waits in the queue.
constexpr size_t MAX_OUT_PACKET = 32 * 1024;

core::ClientTable<Connection> g_clients;
uint32_t g_next_serial = 0;

// The connection is gone. The user goes offline, unless they have another connection (a newer login).
void release_user(Connection& c) {
    User* usr = c.user;
    if (!usr) return;
    c.user = nullptr;
    if (!connection_of(*usr)) usr->online = false;
}

// Closed without a message: the protocol has no packet for this yet.
void on_session_end(uint32_t id, const char*) {
    for (Connection& c : g_clients)
        if (c.fd >= 0 && c.authed && !c.closing && c.session_id == id) disconnect(c);
}

// A packet waiting for the server task. fd and serial identify the connection it was meant for.
struct Outgoing {
    int fd;
    uint32_t serial;
    size_t size;
    uint8_t* bytes;  // malloc'd: C++ exceptions are off, so a failed new would abort, where malloc returns nullptr

    ~Outgoing() { std::free(bytes); }
};

// Runs on the server task. The connection may have closed, and its fd been reused, since the packet was queued.
void send_queued(void* arg) {
    std::unique_ptr<Outgoing> out{static_cast<Outgoing*>(arg)};
    Connection* c = g_clients.find(out->fd);
    if (!c || c->serial != out->serial || c->closing) return;
    httpd_ws_frame_t frame{};
    frame.final = true;
    frame.type = HTTPD_WS_TYPE_BINARY;
    frame.payload = out->bytes;
    frame.len = out->size;
    if (httpd_ws_send_frame_async(core::g_server, c->fd, &frame) != ESP_OK)
        disconnect(*c);
    else
        core::led_pulse();
}

esp_err_t handler(httpd_req_t* req) {
    const int fd = httpd_req_to_sockfd(req);
    if (req->method == HTTP_GET) {  // the handshake has just completed
        Connection* c = g_clients.add(fd);
        if (!c) return ESP_FAIL;
        c->serial = ++g_next_serial;
        return ESP_OK;
    }

    Connection* c = g_clients.find(fd);
    if (!c) return ESP_FAIL;

    httpd_ws_frame_t frame{};
    esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);  // length and type only
    if (err != ESP_OK) return err;
    if (frame.type != HTTPD_WS_TYPE_BINARY || !frame.final || frame.len == 0 || frame.len > MAX_IN_PACKET) {
        core::ws_discard_payload(req, frame);
        return ESP_FAIL;  // closes the connection
    }
    static uint8_t buf[MAX_IN_PACKET];  // only the server task uses it
    frame.payload = buf;
    err = httpd_ws_recv_frame(req, &frame, MAX_IN_PACKET);
    if (err != ESP_OK) return err;

    Reader r{std::span<const uint8_t>(buf, frame.len)};
    const int32_t size = r.i32();
    const int16_t header = r.i16();
    if (!r.ok() || size != int32_t(frame.len) - 4) return ESP_FAIL;
    return handle_packet(*c, uint16_t(header), r) ? ESP_OK : ESP_FAIL;
}

}  // namespace

bool send(Connection& c, const Composer& packet) {
    // Serialized now, while the real composer exists: copying a Composer would slice off its body(). Measured first, so the buffer
    // is exactly the packet's size.
    Writer m = Writer::measuring();
    if (!packet.compose(m)) return false;
    const size_t size = m.size();
    if (size > MAX_OUT_PACKET) {
        ESP_LOGW(TAG, "packet of %u bytes is over the %u byte limit", unsigned(size), unsigned(MAX_OUT_PACKET));
        return false;
    }
    std::unique_ptr<Outgoing> out{new (std::nothrow) Outgoing{c.fd, c.serial, size, static_cast<uint8_t*>(std::malloc(size))}};
    if (!out || !out->bytes) {
        ESP_LOGW(TAG, "no memory for a packet of %u bytes", unsigned(size));
        return false;
    }
    Writer w{std::span<uint8_t>(out->bytes, size)};
    if (!packet.compose(w) || w.size() != size) return false;
    if (httpd_queue_work(core::g_server, send_queued, out.get()) != ESP_OK) return false;
    out.release();  // send_queued owns it now
    return true;
}

void broadcast(const Composer& packet) {
    for (Connection& c : g_clients)
        if (c.fd >= 0 && c.user && !c.closing) send(c, packet);
}

Connection* connection_of(const User& u) {
    for (Connection& c : g_clients)
        if (c.fd >= 0 && c.user == &u && !c.closing) return &c;
    return nullptr;
}

void disconnect(Connection& c) { core::client_close(c); }

void start() {
    core::g_sessions.add_end_listener(on_session_end);
    core::register_uri("/hotel", HTTP_GET, handler, true);
}

void on_socket_closed(int fd) {
    if (Connection* c = g_clients.find(fd)) release_user(*c);
    g_clients.forget(fd);
}

void housekeeping(int64_t now_us) {
    for (Connection& c : g_clients)
        if (c.fd >= 0 && !c.authed && !c.closing && now_us >= c.auth_deadline_us) disconnect(c);
}

}  // namespace hotel
