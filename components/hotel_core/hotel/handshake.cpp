#include "hotel/handshake.hpp"

#include "hotel/events.hpp"

#include <cstdint>
#include <string>
#include <string_view>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

constexpr size_t MACHINE_ID_LENGTH = 64;  // Arcturus's MachineIDEvent.HASH_LENGTH

class PongComposer : public Composer {
public:
    explicit PongComposer(int32_t id) : Composer(packets::out::PONG), id_(id) {}
protected:
    void body(Writer& w) const override { w.i32(id_); }
private:
    int32_t id_;
};

class MachineIdComposer : public Composer {
public:
    explicit MachineIdComposer(std::string_view id) : Composer(packets::out::MACHINE_ID), id_(id) {}
protected:
    void body(Writer& w) const override { w.str(id_); }
private:
    std::string_view id_;
};

// Arcturus's HexUtils.getRandom: lower-case hex digits.
std::string random_hex(size_t length) {
    static constexpr char DIGITS[] = "0123456789abcdef";
    uint8_t bytes[MACHINE_ID_LENGTH / 2];
    platform::random_bytes({bytes, sizeof bytes});
    std::string out;
    for (size_t i = 0; i < length; i++) out += DIGITS[(bytes[(i / 2) % sizeof bytes] >> (i % 2 ? 0 : 4)) & 0xF];
    return out;
}

}  // namespace

// [str production, str platform, int client platform, int device category, ...]: the connection's first packet, the same in every
// revision. Its production chooses the revision the connection speaks from the next packet on (hotel/protocol/revision.hpp); only
// before login, so a session never changes revision. Arcturus reads and ignores it. Nothing is sent back.
bool on_client_hello(Hotel&, Connection& c, Reader& r) {
    const std::string_view production = r.str();
    if (!r.ok()) return false;
    if (!c.authed) c.revision = revision_of(production);
    return true;
}

bool on_client_ping(Hotel&, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    return send(c, PongComposer{id}), true;
}

bool on_machine_id(Hotel&, Connection& c, Reader& r) {
    const std::string_view id = r.str();
    r.str();
    r.str();
    if (!r.ok()) return false;
    if (id.starts_with('~') || id.size() != MACHINE_ID_LENGTH) send(c, MachineIdComposer{random_hex(MACHINE_ID_LENGTH)});
    return true;
}

// [str username]: Arcturus's UsernameEvent (Nitro's GetIgnoredUsers, which it sends once logged in). Nothing is sent back.
bool on_username(Hotel& h, Connection& c, Reader& r) {
    r.str();
    if (!r.ok()) return false;
    h.events.publish(h, UserNamed{*c.user});
    return true;
}

void route_handshake(Router& router) {
    router.add(packets::in::USERNAME, on_username);
    router.add(packets::in::CLIENT_HELLO, on_client_hello, Router::Needs::nothing);
    router.add(packets::in::CLIENT_PING, on_client_ping, Router::Needs::nothing);
    router.add(packets::in::MACHINE_ID, on_machine_id, Router::Needs::nothing);
}

}  // namespace hotel
