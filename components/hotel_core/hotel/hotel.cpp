#include "hotel/hotel.hpp"

#include <cstdlib>
#include <memory>
#include <new>

#include "core/clients.hpp"
#include "core/sessions.hpp"
#include "hotel/handlers.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/users/club.hpp"
#include "hotel/users/user_events.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "hotel";

core::ClientTable<Connection> g_clients;
uint32_t g_next_serial = 0;

// The connection is gone. The user goes offline, unless they have another connection (a newer login).
void release_user(Connection& c) {
    User* usr = c.user;
    if (!usr) return;
    c.user = nullptr;
    if (connection_of(*usr)) return;
    leave_room(*usr, false);
    usr->set_online(false);
}

// Closed without a message: the protocol has no packet for this yet.
void on_session_end(uint32_t id, const char*) {
    for (Connection& c : g_clients)
        if (c.fd >= 0 && c.authed && !c.closing && c.session_id == id) disconnect(c);
}

// A serialized packet waiting to be sent. conn and serial identify the connection it was meant for.
struct Outgoing {
    int conn;
    uint32_t serial;
    size_t size;
    uint8_t* bytes;  // malloc'd: C++ exceptions are off on the ESP32, so a failed new would abort, where malloc returns nullptr

    ~Outgoing() { std::free(bytes); }
};

// Runs on the game thread. The connection may have closed, and its id been reused, since the packet was queued.
void send_queued(const Outgoing& out) {
    Connection* c = g_clients.find(out.conn);
    if (!c || c->serial != out.serial || c->closing) return;
    if (!platform::ws_send_binary(c->fd, {out.bytes, out.size}))
        disconnect(*c);
    else
        platform::activity_pulse();
}

}  // namespace

void start() { core::g_sessions.add_end_listener(on_session_end); }

bool on_open(int conn) {
    Connection* c = g_clients.add(conn);
    if (!c) return false;
    c->serial = ++g_next_serial;
    return true;
}

bool on_message(int conn, std::span<const uint8_t> bytes) {
    Connection* c = g_clients.find(conn);
    if (!c || bytes.size() > MAX_IN_PACKET) return false;
    Reader r{bytes};
    const int32_t size = r.i32();
    const int16_t header = r.i16();
    if (!r.ok() || size != int32_t(bytes.size()) - 4) return false;
    return handle_packet(*c, uint16_t(header), r);
}

void on_closed(int conn) {
    if (Connection* c = g_clients.find(conn)) release_user(*c);
    g_clients.forget(conn);
}

void housekeeping(int64_t now_us) {
    for (Connection& c : g_clients)
        if (c.fd >= 0 && !c.authed && !c.closing && now_us >= c.auth_deadline_us) disconnect(c);
    expire_club(now_us / core::US_PER_S);
    flush_user_changes();  // in case posting the flush failed
}

bool send(Connection& c, const Composer& packet) {
    // Serialized now, while the real composer exists: copying a Composer would slice off its body(). Measured first, so the buffer
    // is exactly the packet's size.
    Writer m = Writer::measuring();
    if (!packet.compose(m)) return false;
    const size_t size = m.size();
    if (size > MAX_OUT_PACKET) {
        LOGW(TAG, "packet of %u bytes is over the %u byte limit", unsigned(size), unsigned(MAX_OUT_PACKET));
        return false;
    }
    std::shared_ptr<Outgoing> out{new (std::nothrow) Outgoing{c.fd, c.serial, size, static_cast<uint8_t*>(std::malloc(size))}};
    if (!out || !out->bytes) {
        LOGW(TAG, "no memory for a packet of %u bytes", unsigned(size));
        return false;
    }
    Writer w{std::span<uint8_t>(out->bytes, size)};
    if (!packet.compose(w) || w.size() != size) return false;
    return platform::post([out] { send_queued(*out); });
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

}  // namespace hotel
