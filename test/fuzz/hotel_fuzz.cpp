// The /hotel endpoint, as a client on the internet can reach it: two users logged in (Alice on connection 1, Bob on 2), a room of
// Alice's with a model in the cache, and then whatever the input sends, with room ticks and housekeeping in between. Redis is not
// started, so what asks it gets the answer to Redis being down.
//
// Each operation: [op] then
//   op % 8 < 5   a packet from connection 1 + (op >> 7): [int16 header][uint8 n][n bytes of body]
//   op % 8 == 5  raw bytes, framing and all, from that connection: [uint8 n][n bytes]
//   op % 8 == 6  a room tick, 500 ms later
//   op % 8 == 7  housekeeping, a second later
// A connection the hotel would close (on_message false) is closed, and later operations from it go nowhere.
#include <memory>

#include "core/sessions.hpp"
#include "fuzz.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/cycle.hpp"
#include "hotel/rooms/models.hpp"
#include "hotel/rooms/rooms.hpp"

namespace {

// Kept here, as the cache only holds models while something uses them.
const std::shared_ptr<const hotel::RoomModel>& model() {
    static const auto m = hotel::RoomModel::parse("fuzz_model", "0|0|2|0|0000000\r\n0xx0x00\r\n0001000\r\n0002100\r\n00x0000");
    return m;
}

struct Client {
    int conn;
    const char* user;
    uint32_t session = 0;
    bool open = false;
};

bool log_in(hotel::Hotel& h, Client& c) {
    char token[65];
    const core::Session* s = core::g_sessions.create(c.user, 600, token);
    if (!s) return false;
    c.session = s->id;
    c.open = hotel::on_open(h, c.conn);
    const std::string_view t(token);
    std::string body;
    body += char(t.size() >> 8);
    body += char(t.size());
    body += t;
    if (c.open && !hotel::on_message(h, c.conn, fuzz::packet(hotel::packets::in::SECURE_LOGIN, body))) {
        hotel::on_closed(h, c.conn);
        c.open = false;
    }
    return c.open;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (!model()) __builtin_trap();
    hotel::cache_room_model(model());
    fake::sent.clear();
    auto h = std::make_unique<hotel::Hotel>();
    Client clients[2] = {{1, "Alice"}, {2, "Bob"}};
    for (Client& c : clients) log_in(*h, c);
    fake::run_posted();
    // The setup must take, or the fuzzer would only ever see a client that is not logged in.
    const hotel::User* alice = h->users.find_by_username("Alice");
    if (!clients[0].open || !clients[1].open || !alice || !h->users.find_by_username("Bob")) __builtin_trap();
    if (!h->rooms.create(alice->id, alice->username(), "Fuzz", "a room", "fuzz_model", 1, 25, 0)) __builtin_trap();

    fuzz::Input in(data, size);
    while (!in.empty()) {
        const uint8_t op = in.u8();
        Client& c = clients[op >> 7];
        switch (op % 8) {
            case 5: {
                const std::string_view raw = in.bytes(in.u8());
                if (c.open && !hotel::on_message(*h, c.conn, {reinterpret_cast<const uint8_t*>(raw.data()), raw.size()})) {
                    hotel::on_closed(*h, c.conn);
                    c.open = false;
                }
                break;
            }
            case 6:
                fake::now_us += hotel::ROOM_TICK_US;
                hotel::cycle_rooms(*h);
                break;
            case 7:
                fake::now_us += 1000000;
                hotel::housekeeping(*h, fake::now_us);
                break;
            default: {
                const uint16_t header = in.u16();
                const std::vector<uint8_t> p = fuzz::packet(header, in.bytes(in.u8()));
                if (c.open && !hotel::on_message(*h, c.conn, p)) {
                    hotel::on_closed(*h, c.conn);
                    c.open = false;
                }
            }
        }
        fake::run_posted();
        fake::sent.clear();
    }

    for (Client& c : clients) {
        if (c.open) hotel::on_closed(*h, c.conn);
        if (c.session) core::g_sessions.end(c.session, "done");
    }
    fake::run_posted();
    h.reset();
    fake::run_posted();
    fake::sent.clear();
    fake::closed.clear();
    return 0;
}
