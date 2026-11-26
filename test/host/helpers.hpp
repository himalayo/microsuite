// Shared by the hotel's tests (login_test, users_test, messenger_test, navigator_test, rooms_test): the hotel core on the fake
// platform, driven the way a platform's endpoint drives it. Connections open, send messages and close through hotel::on_open /
// on_message / on_closed, and posted work runs when the test says so. No ESP32 needed. RCON commands are left out: they need cJSON,
// which the host tests do not have.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/config.hpp"
#include "core/resp.hpp"
#include "core/sessions.hpp"
#include "fake_platform.hpp"
#include "hotel/common/permissions.hpp"
#include "hotel/hotel.hpp"
#include "hotel/messenger/friend_graph.hpp"
#include "hotel/messenger/friends.hpp"
#include "hotel/navigator/composers.hpp"
#include "hotel/navigator/navigator.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/cycle.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/club.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

inline int g_failures = 0;

// The hotel the tests drive, as the app's would be.
inline hotel::Hotel g_hotel;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                          \
        }                                                                          \
    } while (0)

// [int32 length][int16 2419][int16 ticket length][ticket]
inline std::vector<uint8_t> login_packet(std::string_view ticket) {
    std::vector<uint8_t> p;
    auto i32 = [&](uint32_t v) {
        for (int s = 24; s >= 0; s -= 8) p.push_back(uint8_t(v >> s));
    };
    auto i16 = [&](uint16_t v) {
        p.push_back(uint8_t(v >> 8));
        p.push_back(uint8_t(v));
    };
    i32(uint32_t(2 + 2 + ticket.size()));
    i16(hotel::packets::in::SECURE_LOGIN);
    i16(uint16_t(ticket.size()));
    p.insert(p.end(), ticket.begin(), ticket.end());
    return p;
}

inline uint16_t header_of(const fake::Sent& s) { return s.bytes.size() >= 6 ? uint16_t(s.bytes[4] << 8 | s.bytes[5]) : 0; }

inline std::vector<uint16_t> headers_sent_to(int conn) {
    std::vector<uint16_t> out;
    for (const fake::Sent& s : fake::sent)
        if (s.conn == conn) out.push_back(header_of(s));
    return out;
}

// A new session's token. There are only core::MAX_SESSIONS (8) sessions at a time, and users last, so later tests reuse the
// usernames of earlier ones.
inline std::string token_for(const char* user) {
    char token[65];
    CHECK(core::g_sessions.create(user, 60, token) != nullptr);
    return token;
}

inline bool login(int conn, const std::string& token) {
    if (!hotel::on_open(g_hotel, conn)) return false;
    return hotel::on_message(g_hotel, conn, login_packet(token));
}

// Each test starts with no connections, nothing queued, and the sessions of earlier tests expired.
inline void begin() {
    fake::sent.clear();
    fake::closed.clear();
    fake::send_fails = false;
    fake::run_posted();
    fake::now_us += 3600 * core::US_PER_S;
    core::g_sessions.end_expired();
}

inline void end(std::initializer_list<int> conns) {
    for (int c : conns) hotel::on_closed(g_hotel, c);
    fake::run_posted();
}

namespace out = hotel::packets::out;

// What every login sends after SecureLoginOK, UserHomeRoom, UserEffectsList and UserClothes. Redis is not started here, so
// UserClothes and InventoryAchievements, which ask it, are sent at once, empty when they needed it.
inline const std::vector<uint16_t> LOGIN_TAIL = {out::NEW_USER_IDENTITY,      out::USER_PERMISSIONS,      out::AVAILABILITY_STATUS_MESSAGE,
                                          out::PING,                   out::ENABLE_NOTIFICATIONS,  out::USER_ACHIEVEMENT_SCORE,
                                          out::IS_FIRST_LOGIN_OF_DAY,  out::MYSTERY_BOX_KEYS,      out::BUILDERS_CLUB_EXPIRED,
                                          out::CFH_TOPICS,             out::FAVORITE_ROOMS_COUNT,  out::GAME_CENTER_GAME_LIST,
                                          out::GAME_CENTER_ACCOUNT_INFO, out::GAME_CENTER_ACCOUNT_INFO, out::USER_CLUB,
                                          out::INVENTORY_ACHIEVEMENTS};

// The first packet with this header sent to conn, or nullptr.
inline const fake::Sent* sent_with(int conn, uint16_t header) {
    for (const fake::Sent& s : fake::sent)
        if (s.conn == conn && header_of(s) == header) return &s;
    return nullptr;
}

inline std::vector<uint8_t> request_packet(uint16_t header) {
    return {0, 0, 0, 2, uint8_t(header >> 8), uint8_t(header)};
}

// A packet whose body is the bytes of body: put_i32 and put_bool add to it.
inline std::vector<uint8_t> packet_with(uint16_t header, const std::vector<uint8_t>& body) {
    const uint32_t n = uint32_t(body.size() + 2);
    std::vector<uint8_t> p = {uint8_t(n >> 24), uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n), uint8_t(header >> 8), uint8_t(header)};
    p.insert(p.end(), body.begin(), body.end());
    return p;
}

inline void put_i32(std::vector<uint8_t>& b, int32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) b.push_back(uint8_t(uint32_t(v) >> shift));
}

inline void put_str(std::vector<uint8_t>& b, std::string_view v) {
    b.push_back(uint8_t(v.size() >> 8));
    b.push_back(uint8_t(v.size()));
    b.insert(b.end(), v.begin(), v.end());
}

inline std::vector<uint8_t> str_body(std::string_view v) {
    std::vector<uint8_t> b;
    put_str(b, v);
    return b;
}

// Reads a packet body the way Nitro does: big-endian int32, int16-prefixed strings, one-byte booleans.
struct BodyReader {
    const std::vector<uint8_t>& b;
    size_t pos = 6;  // past [int32 length][int16 header]
    bool ok = true;

    int32_t i32() {
        if (pos + 4 > b.size()) return ok = false, 0;
        const int32_t v = int32_t(uint32_t(b[pos]) << 24 | uint32_t(b[pos + 1]) << 16 | uint32_t(b[pos + 2]) << 8 | b[pos + 3]);
        pos += 4;
        return v;
    }
    bool boolean() {
        if (pos + 1 > b.size()) return ok = false, false;
        return b[pos++] != 0;
    }
    int16_t i16() {
        if (pos + 2 > b.size()) return ok = false, int16_t(0);
        const int16_t v = int16_t(uint16_t(b[pos] << 8 | b[pos + 1]));
        pos += 2;
        return v;
    }
    std::string str() {
        if (pos + 2 > b.size()) return ok = false, std::string();
        const size_t n = size_t(b[pos]) << 8 | b[pos + 1];
        pos += 2;
        if (pos + n > b.size()) return ok = false, std::string();
        std::string v(b.begin() + long(pos), b.begin() + long(pos + n));
        pos += n;
        return v;
    }
    bool at_end() const { return ok && pos == b.size(); }
};

// ---- tests ----

// The UserPermissions body from the login packets sent to conn: {club level, security level, ambassador}, or {-1, -1, false}.
struct Permissions {
    int32_t club, level;
    bool ambassador;
    bool operator==(const Permissions&) const = default;
};

inline Permissions permissions_sent_to(int conn) {
    for (const fake::Sent& sent : fake::sent) {
        if (sent.conn != conn || header_of(sent) != hotel::packets::out::USER_PERMISSIONS) continue;
        BodyReader r{sent.bytes};
        Permissions p{r.i32(), r.i32(), r.boolean()};
        if (r.at_end()) return p;
    }
    return {-1, -1, false};
}

// The UserClub body sent to conn: {days, response type, ever member, past VIP days, minutes left}, or all -1.
struct Club {
    int32_t days, response;
    bool ever;
    int32_t past_days, minutes;
    bool operator==(const Club&) const = default;
};

// One room as NewNavigatorSearchResults lists it.
struct ListedRoom {
    int32_t id, owner_id, state, users, users_max, score, category;
    std::string name, owner_name, description;
    std::vector<std::string> tags;
};

inline ListedRoom read_listed_room(BodyReader& r) {
    ListedRoom room{};
    room.id = r.i32();
    room.name = r.str();
    room.owner_id = r.i32();
    room.owner_name = r.str();
    room.state = r.i32();
    room.users = r.i32();
    room.users_max = r.i32();
    room.description = r.str();
    CHECK(r.i32() == 0);
    room.score = r.i32();
    CHECK(r.i32() == 0);
    room.category = r.i32();
    for (int32_t n = r.i32(); n > 0 && r.ok; n--) room.tags.push_back(std::string(r.str()));  // r.ok: a bad count stops
    CHECK(r.i32() == 8);  // a guest room, not in a group, not promoted
    return room;
}

inline std::vector<uint8_t> i32_body(int32_t v) {
    std::vector<uint8_t> b;
    put_i32(b, v);
    return b;
}

struct Test {
    const char* name;
    void (*fn)();
};

// Starts the hotel and runs the tests in order, each on what the ones before left.
inline int run_tests(std::initializer_list<Test> tests) {
    hotel::start(g_hotel);
    for (const Test& t : tests) {
        const int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
