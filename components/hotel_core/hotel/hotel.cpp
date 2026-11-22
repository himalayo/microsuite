#include "hotel/hotel.hpp"

#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

#include "core/clients.hpp"
#include "core/sessions.hpp"
#include "hotel/handlers.hpp"
#include "hotel/messenger/friends.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/users/club.hpp"
#include "hotel/users/user_events.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "hotel";

// The connection is gone. The user goes offline, unless they have another connection (a newer login).
void release_user(Hotel& h, Connection& c) {
    User* usr = std::exchange(c.user, nullptr);
    if (!usr || usr->connection != &c) return;
    usr->connection = nullptr;
    leave_room(h, *usr, false);
    usr->set_online(false);
}

// Writes the connection's outbox, if it is still the connection it was queued for: the connection may have closed, and its slot
// been reused, since. A new connection has a new serial, and a forgotten slot serial 0.
void flush(Connection& c, uint32_t serial) {
    if (c.serial != serial) return;
    c.flush_posted = false;
    std::vector<OutPacket> out = std::exchange(c.outbox, {});
    if (c.fd < 0 || c.closing || out.empty()) return;
    std::vector<std::span<const uint8_t>> messages;
    messages.reserve(out.size());
    for (const OutPacket& p : out) messages.emplace_back(p.bytes.get(), p.size);
    if (!platform::ws_send_binaries(c.fd, messages))
        disconnect(c);
    else
        platform::activity_pulse();
}

// UserRemoving: every connection logged in as them, the current one and any older one still closing, is closed and unauthed, so
// nothing it still sends reaches a handler. Last of the hotel's listeners: the ones before may still send to the user.
void log_out_removed(Hotel& h, const UserRemoving& e) {
    for (Connection& c : h.clients) {
        if (c.user != &e.user) continue;
        c.user = nullptr;
        c.authed = false;
        disconnect(c);
    }
    e.user.connection = nullptr;
}

}  // namespace

Hotel::Hotel() : users([this] { schedule_user_changes(*this); }) {
    // The hotel's own listeners, in the order they are told.
    events.listen<UserChanged>(friends_on_user_changed);
    events.listen<UserRemoving>(rooms_on_user_removing);
    events.listen<UserRemoving>(friends_on_user_removing);
    events.listen<UserRemoving>(log_out_removed);
}

void start(Hotel& h) {
    // Closed without a message: the protocol has no packet for this yet.
    core::g_sessions.add_end_listener([&h](uint32_t id, const char*) {
        for (Connection& c : h.clients)
            if (c.fd >= 0 && c.authed && !c.closing && c.session_id == id) disconnect(c);
    });
}

bool on_open(Hotel& h, int conn) {
    Connection* c = h.clients.add(conn);
    if (!c) return false;
    c->serial = ++h.next_serial;
    return true;
}

bool on_message(Hotel& h, int conn, std::span<const uint8_t> bytes) {
    Connection* c = h.clients.find(conn);
    if (!c || bytes.size() > MAX_IN_PACKET) return false;
    if (c->closing) return true;  // on its way out (replaced by a newer login, or its user removed): nothing more from it
    Reader r{bytes};
    const int32_t size = r.i32();
    const int16_t header = r.i16();
    if (!r.ok() || size != int32_t(bytes.size()) - 4) return false;
    return handle_packet(h, *c, uint16_t(header), r);
}

void on_closed(Hotel& h, int conn) {
    if (Connection* c = h.clients.find(conn)) release_user(h, *c);
    h.clients.forget(conn);
}

void housekeeping(Hotel& h, int64_t now_us) {
    for (Connection& c : h.clients) {
        if (c.fd >= 0 && !c.authed && !c.closing && now_us >= c.auth_deadline_us) disconnect(c);
        if (!c.outbox.empty() && !c.flush_posted) flush(c, c.serial);  // its flush could not be posted
    }
    expire_club(h.users, now_us / core::US_PER_S);
    flush_user_changes(h);  // in case posting the flush failed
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
    if (c.outbox.size() >= core::MAX_OUTBOX) {
        LOGW(TAG, "%u packets already waiting for connection %d: one dropped", unsigned(c.outbox.size()), c.fd);
        return false;
    }
    OutPacket out{std::unique_ptr<uint8_t[], OutPacket::Free>(static_cast<uint8_t*>(std::malloc(size))), size};
    if (!out.bytes) {
        LOGW(TAG, "no memory for a packet of %u bytes", unsigned(size));
        return false;
    }
    Writer w{std::span<uint8_t>(out.bytes.get(), size)};
    if (!packet.compose(w) || w.size() != size) return false;
    c.outbox.push_back(std::move(out));
    // One flush per connection however many packets it gets meanwhile. When the post fails, housekeeping flushes it.
    if (!c.flush_posted) c.flush_posted = platform::post([conn = &c, serial = c.serial] { flush(*conn, serial); });
    return true;
}

void broadcast(Hotel& h, const Composer& packet) {
    for (Connection& c : h.clients)
        if (c.fd >= 0 && c.user && !c.closing) send(c, packet);
}

Connection* connection_of(const User& u) { return u.connection && !u.connection->closing ? u.connection : nullptr; }

void disconnect(Connection& c) { core::client_close(c); }

bool query_for(Hotel& h, const User& user, std::vector<core::redis::Command> commands, UserReply done) {
    return core::redis::query(std::move(commands), [&h, ref = user.ref(), done = std::move(done)](core::redis::Result& r) {
        if (User* u = h.users.find(ref)) done(h, *u, r);
    });
}

bool remove_user(Hotel& h, UserRef ref) {
    User* u = h.users.find(ref);
    if (!u) return false;
    h.events.publish(h, UserRemoving{*u});
    if (h.users.remove(ref)) return true;
    LOGE(TAG, "user %ld still linked after UserRemoving: not removed", long(ref.id));
    return false;
}

}  // namespace hotel
