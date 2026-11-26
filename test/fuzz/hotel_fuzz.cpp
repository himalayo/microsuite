// The /hotel endpoint, as a client on the internet can reach it: two users logged in (Alice on connection 1, Bob on 2), a room of
// Alice's with a model in the cache, and then whatever the input sends, with room ticks and housekeeping in between.
//
// Redis is test/fuzz/fake_redis.hpp's, so core/redis.cpp is not linked (the "fuzz: own redis" line below): a query waits until
// the input answers it, so a user can leave, or go offline, before the answer comes. The hotel's catalog data (room models, room
// categories, achievements, clothing, furniture, the shop) is in the formats scripts/load_*.py write. Alice has clothing and
// furniture.
//
// Each operation: [op] then
//   op % 8 < 4   a packet from connection 1 + (op >> 7): [int16 header][uint8 n][n bytes of body]
//   op % 8 == 4  the oldest Redis query is answered: [mode], mode % 3 is 0 Redis down, 1 the catalog's answer, 2 a reply per command
//                read from the input (fuzz::answer)
//   op % 8 == 5  raw bytes, framing and all, from that connection: [uint8 n][n bytes]
//   op % 8 == 6  a room tick, 500 ms later
//   op % 8 == 7  housekeeping, a second later
// A connection the hotel would close (on_message false) is closed, and later operations from it go nowhere.
//
// FUZZ_TRACE=1 prints each operation and the headers of the packets the hotel sent back, for checking that a seed does what it
// should: build-fuzz/hotel_fuzz test/fuzz/seeds/hotel_fuzz/catalog.
//
// fuzz: own redis
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>

#include "core/sessions.hpp"
#include "fake_redis.hpp"
#include "fuzz.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/cycle.hpp"
#include "hotel/rooms/models.hpp"
#include "hotel/rooms/rooms.hpp"
#include "platform/platform.hpp"

using fuzz::array;
using fuzz::bulk;
using fuzz::Command;
using fuzz::integer;
using fuzz::Reply;

namespace {

// ---- Redis: test/fuzz/fake_redis.hpp, with this catalog ----

std::string big_heightmap() {
    std::string rows;
    for (int y = 0; y < 24; y++) {
        if (y) rows += "\r\n";
        for (int x = 0; x < 24; x++) rows += (x * 7 + y * 3) % 11 == 0 ? 'x' : char('0' + (x + y) / 6 % 10);
    }
    return rows;
}

// The catalog, as scripts/load_room_models.py, load_navigator.py and load_achievements.py write it.
const std::map<std::string, std::string>& models() {
    static const std::map<std::string, std::string> m = {
        {"model_a", "0|2|2|0|x0000\r\n00000\r\n00000\r\n0x110\r\n00221"},
        {"model_club", "1|0|4|1|0000\r\n0000\r\n0000"},
        {"model_big", "1|1|2|0|" + big_heightmap()},
    };
    return m;
}
const std::map<std::string, std::string> CATEGORIES = {
    {"1", "1|25|0|1|0|1|${navigator.flatcategory.global.GENERAL}|General"},
    {"2", "1|50|1|0|1|2|trading|Trading"},
    {"3", "7|10|0|0|0|3|staff|Staff only"},
};
const std::map<std::string, std::string> ACHIEVEMENTS = {
    {"RoomEntry", "1|explore|1:1:10:0:10,2:3:20:0:20,3:6:30:5:30"},
    {"FriendListSize", "2|social|1:1:5:0:10,2:2:10:0:20"},
    {"Motto", "3|identity|1:1:0:0:5"},
};
const std::map<std::string, std::pair<std::string, std::string>> CLOTHING = {
    {"clothing:1", {"clothing_shirt", "1,2,3"}},
    {"clothing:2", {"clothing_hat", "x,7"}},
};

Reply hash(const std::map<std::string, std::string>& m) {
    std::vector<Reply> items;
    for (const auto& [k, v] : m) {
        items.push_back(bulk(k));
        items.push_back(bulk(v));
    }
    return array(std::move(items));
}

Reply field(const std::map<std::string, std::string>& m, const std::string& name) {
    const auto it = m.find(name);
    return it == m.end() ? Reply{} : bulk(it->second);
}

// What the catalog's Redis answers to one command; nil for anything else.
Reply catalog_reply(const Command& c) {
    if (c.size() == 3 && c[0] == "HGET" && c[1] == "room_models") return field(models(), c[2]);
    if (c.size() == 3 && c[0] == "HEXISTS" && c[1] == "room_models") return integer(models().count(c[2]));
    if (c.size() == 3 && c[0] == "HGET" && c[1] == "navigator:flatcats") return field(CATEGORIES, c[2]);
    if (c.size() == 2 && c[0] == "HGETALL" && c[1] == "navigator:flatcats") return hash(CATEGORIES);
    if (c.size() == 3 && c[0] == "HGET" && c[1] == "achievements") return field(ACHIEVEMENTS, c[2]);
    if (c.size() == 2 && c[0] == "HGETALL" && c[1] == "achievements") return hash(ACHIEVEMENTS);
    if (c.size() >= 2 && c[0] == "HMGET" && c[1].starts_with("furni:")) return fuzz::furni_reply(c);
    if (c.size() >= 2 && (c[1].starts_with("catalog:") || c[0] == "EVAL")) return fuzz::shop_reply(c);
    if (c.size() >= 2 && c[0] == "HMGET") {
        const auto it = CLOTHING.find(c[1]);
        std::vector<Reply> items;
        for (size_t i = 2; i < c.size(); i++)
            items.push_back(it == CLOTHING.end() ? Reply{} : bulk(c[i] == "name" ? it->second.first : it->second.second));
        return array(std::move(items));
    }
    return {};
}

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
    // Alice owns clothing, so what asks for her wardrobe asks Redis.
    if (hotel::User* a = h->users.find_by_username("Alice")) {
        a->inventory.wardrobe.add_clothing(1);
        a->inventory.wardrobe.add_clothing(2);
        a->inventory.wardrobe.add_clothing(99);
        // And furniture: what the inventory shows asks Redis for its definitions (fake_redis.hpp's furni_catalog), one unknown.
        for (int32_t definition : {1, 2, 3, 2, 5, 6}) a->inventory.items.add(definition, definition == 3 ? "2" : "");
    }

    static const bool trace = std::getenv("FUZZ_TRACE") != nullptr;
    static constexpr const char* OPS[] = {"packet", "packet", "packet", "packet", "Redis", "raw", "tick", "housekeeping"};
    fuzz::Input in(data, size);
    while (!in.empty()) {
        const uint8_t op = in.u8();
        if (trace) std::fprintf(stderr, "op %u (%s), %zu Redis queries waiting:", op & 0x80 ? 2u : 1u,
                                OPS[op % 8],
                                fuzz::g_queries.size());
        Client& c = clients[op >> 7];
        switch (op % 8) {
            case 4:
                fuzz::answer(in, catalog_reply);
                break;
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
        if (trace) {
            for (const fake::Sent& m : fake::sent)
                if (m.bytes.size() >= 6) std::fprintf(stderr, " %d:%u", m.conn, unsigned(m.bytes[4] << 8 | m.bytes[5]));
            std::fprintf(stderr, "\n");
        }
        fake::sent.clear();
    }

    for (Client& c : clients) {
        if (c.open) hotel::on_closed(*h, c.conn);
        if (c.session) core::g_sessions.end(c.session, "done");
    }
    fake::run_posted();
    // Answers can ask again (a login's InventoryAchievements, then FriendListSize): down until nothing waits.
    do {
        fuzz::answer_all_down();
        fake::run_posted();
    } while (!fuzz::g_queries.empty());
    h.reset();
    fake::run_posted();
    fake::sent.clear();
    fake::closed.clear();
    return 0;
}
