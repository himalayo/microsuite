// host_test: link hotel_core
// The hotel core running on the fake platform, driven the way a platform's endpoint drives it: connections open, send messages and
// close through hotel::on_open / on_message / on_closed, and posted work runs when the test says so. No ESP32 needed.
// RCON commands are left out: they need cJSON, which the host tests do not have.
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                          \
        }                                                                          \
    } while (0)

// [int32 length][int16 2419][int16 ticket length][ticket]
std::vector<uint8_t> login_packet(std::string_view ticket) {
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

uint16_t header_of(const fake::Sent& s) { return s.bytes.size() >= 6 ? uint16_t(s.bytes[4] << 8 | s.bytes[5]) : 0; }

std::vector<uint16_t> headers_sent_to(int conn) {
    std::vector<uint16_t> out;
    for (const fake::Sent& s : fake::sent)
        if (s.conn == conn) out.push_back(header_of(s));
    return out;
}

bool was_closed(int conn) {
    for (int c : fake::closed)
        if (c == conn) return true;
    return false;
}

// A new session's token. Users are never removed and there are only core::MAX_SESSIONS (8) of them, so later tests reuse the
// usernames of earlier ones.
std::string token_for(const char* user) {
    char token[65];
    CHECK(core::g_sessions.create(user, 60, token) != nullptr);
    return token;
}

bool login(int conn, const std::string& token) {
    if (!hotel::on_open(conn)) return false;
    return hotel::on_message(conn, login_packet(token));
}

// Each test starts with no connections, nothing queued, and the sessions of earlier tests expired.
void begin() {
    fake::sent.clear();
    fake::closed.clear();
    fake::send_fails = false;
    fake::run_posted();
    fake::now_us += 3600 * core::US_PER_S;
    core::g_sessions.end_expired();
}
void end(std::initializer_list<int> conns) {
    for (int c : conns) hotel::on_closed(c);
    fake::run_posted();
}

namespace out = hotel::packets::out;

// What every login sends after SecureLoginOK, UserHomeRoom, UserEffectsList and UserClothes. Redis is not started here, so
// UserClothes and InventoryAchievements, which ask it, are sent at once, empty when they needed it.
const std::vector<uint16_t> LOGIN_TAIL = {out::NEW_USER_IDENTITY,      out::USER_PERMISSIONS,      out::AVAILABILITY_STATUS_MESSAGE,
                                          out::PING,                   out::ENABLE_NOTIFICATIONS,  out::USER_ACHIEVEMENT_SCORE,
                                          out::IS_FIRST_LOGIN_OF_DAY,  out::MYSTERY_BOX_KEYS,      out::BUILDERS_CLUB_EXPIRED,
                                          out::CFH_TOPICS,             out::FAVORITE_ROOMS_COUNT,  out::GAME_CENTER_GAME_LIST,
                                          out::GAME_CENTER_ACCOUNT_INFO, out::GAME_CENTER_ACCOUNT_INFO, out::USER_CLUB,
                                          out::INVENTORY_ACHIEVEMENTS};

std::vector<uint16_t> login_packets(bool first_login) {
    std::vector<uint16_t> v = {out::SECURE_LOGIN_OK, out::USER_HOME_ROOM, out::USER_EFFECTS_LIST, out::USER_CLOTHES};
    v.insert(v.end(), LOGIN_TAIL.begin(), LOGIN_TAIL.end());
    if (first_login) v.push_back(out::NAVIGATOR_SAVED_SEARCHES);
    return v;
}
const std::vector<uint16_t> LOGIN_PACKETS = login_packets(true);

std::vector<uint8_t> request_packet(uint16_t header) {
    return {0, 0, 0, 2, uint8_t(header >> 8), uint8_t(header)};
}

// A packet whose body is the bytes of body: put_i32 and put_bool add to it.
std::vector<uint8_t> packet_with(uint16_t header, const std::vector<uint8_t>& body) {
    const uint32_t n = uint32_t(body.size() + 2);
    std::vector<uint8_t> p = {uint8_t(n >> 24), uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n), uint8_t(header >> 8), uint8_t(header)};
    p.insert(p.end(), body.begin(), body.end());
    return p;
}
void put_i32(std::vector<uint8_t>& b, int32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) b.push_back(uint8_t(uint32_t(v) >> shift));
}
void put_str(std::vector<uint8_t>& b, std::string_view v) {
    b.push_back(uint8_t(v.size() >> 8));
    b.push_back(uint8_t(v.size()));
    b.insert(b.end(), v.begin(), v.end());
}
std::vector<uint8_t> str_body(std::string_view v) {
    std::vector<uint8_t> b;
    put_str(b, v);
    return b;
}
std::vector<uint8_t> ids_body(std::initializer_list<int32_t> ids, int32_t count = -1) {
    std::vector<uint8_t> b;
    put_i32(b, count < 0 ? int32_t(ids.size()) : count);
    for (int32_t id : ids) put_i32(b, id);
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

void login_sends_the_login_packets() {
    begin();
    const std::string token = token_for("alice");
    CHECK(login(10, token));
    CHECK(fake::sent.empty());  // queued, not sent yet: sends happen in posted work
    fake::run_posted();
    CHECK(headers_sent_to(10) == LOGIN_PACKETS);
    hotel::User* alice = hotel::g_users.find_by_username("alice");
    CHECK(alice && alice->online() && hotel::connection_of(*alice));
    end({10});
    CHECK(alice && !alice->online());
}

void bad_ticket_closes() {
    begin();
    CHECK(hotel::on_open(11));
    CHECK(!hotel::on_message(11, login_packet(std::string(64, 'f'))));
    fake::run_posted();
    CHECK(fake::sent.empty());
    end({11});
}

void malformed_messages_close() {
    begin();
    CHECK(hotel::on_open(12));
    auto p = login_packet(token_for("bob"));
    p[3] = 99;  // wrong length prefix
    CHECK(!hotel::on_message(12, p));
    CHECK(!hotel::on_message(12, std::vector<uint8_t>{0, 0}));  // shorter than a header
    CHECK(!hotel::on_message(12, std::vector<uint8_t>(hotel::MAX_IN_PACKET + 1, 0)));
    CHECK(!hotel::on_message(99, login_packet("x")));  // never opened
    end({12});
}

void unknown_packets_are_ignored() {
    begin();
    CHECK(hotel::on_open(13));
    const std::vector<uint8_t> unknown{0, 0, 0, 4, 0x27, 0x0f, 1, 2};  // header 9999, two body bytes
    CHECK(hotel::on_message(13, unknown));
    fake::run_posted();
    CHECK(fake::sent.empty() && fake::closed.empty());
    end({13});
}

void silent_connection_times_out() {
    begin();
    CHECK(hotel::on_open(14));
    hotel::housekeeping(fake::now_us + core::AUTH_TIMEOUT_US - 1);
    CHECK(!was_closed(14));
    hotel::housekeeping(fake::now_us + core::AUTH_TIMEOUT_US);
    CHECK(was_closed(14));
    end({14});
}

void logged_in_connection_does_not_time_out() {
    begin();
    CHECK(login(15, token_for("carol")));
    hotel::housekeeping(fake::now_us + 10 * core::AUTH_TIMEOUT_US);
    CHECK(!was_closed(15));
    end({15});
}

void second_login_replaces_the_first() {
    begin();
    const std::string token = token_for("dave");
    CHECK(login(16, token));
    CHECK(login(17, token));
    CHECK(was_closed(16) && !was_closed(17));
    hotel::User* dave = hotel::g_users.find_by_username("dave");
    CHECK(dave && hotel::connection_of(*dave) && hotel::connection_of(*dave)->fd == 17);
    hotel::on_closed(16);  // the old socket closes: dave stays online through the new one
    CHECK(dave && dave->online());
    hotel::on_closed(17);
    CHECK(dave && !dave->online());
    end({});
}

void ended_session_disconnects() {
    begin();
    const std::string token = token_for("erin");
    CHECK(login(18, token));
    const core::Session* s = core::g_sessions.find_by_token(token);
    CHECK(s != nullptr);
    if (s) core::g_sessions.end(s->id, "logout");
    CHECK(was_closed(18));
    end({18});
}

void packets_for_a_closed_connection_are_dropped() {
    begin();
    CHECK(login(19, token_for("frank")));
    hotel::on_closed(19);  // closes before the queued login packets are sent
    CHECK(hotel::on_open(19));  // and its id is reused right away
    fake::run_posted();
    CHECK(headers_sent_to(19).empty());
    end({19});
}

void send_failure_disconnects() {
    begin();
    CHECK(login(20, token_for("grace")));
    fake::send_fails = true;
    fake::run_posted();
    CHECK(was_closed(20));
    end({20});
}

void table_full_refuses() {
    begin();
    std::vector<int> conns;
    for (int i = 0; i < int(core::MAX_SOCKETS); i++) {
        CHECK(hotel::on_open(100 + i));
        conns.push_back(100 + i);
    }
    CHECK(!hotel::on_open(200));
    for (int c : conns) hotel::on_closed(c);
    CHECK(hotel::on_open(200));
    end({200});
}

void redis_down_sends_empty_lists() {
    // With clothing owned, UserClothes asks Redis, and so does InventoryAchievements. Redis is not started here, so both queries fail
    // at once, and both are sent empty, in their places: the client still gets every login packet.
    begin();
    const std::string token = token_for("heidi");
    CHECK(login(21, token));
    fake::run_posted();
    hotel::User* heidi = hotel::g_users.find_by_username("heidi");
    CHECK(heidi != nullptr);
    if (heidi) heidi->inventory.wardrobe.add_clothing(1);
    fake::sent.clear();
    CHECK(login(22, token));
    fake::run_posted();
    CHECK(headers_sent_to(22) == login_packets(false));  // heidi's second login: no default searches
    for (const fake::Sent& sent : fake::sent) {
        BodyReader r{sent.bytes};
        if (header_of(sent) == out::USER_CLOTHES) CHECK(r.i32() == 0 && r.i32() == 0 && r.at_end());
        if (header_of(sent) == out::INVENTORY_ACHIEVEMENTS) CHECK(r.i32() == 0 && r.at_end());
    }
    end({21, 22});
}

void new_user_identity_is_one() {
    begin();
    CHECK(login(23, token_for("ivan")));
    fake::run_posted();
    for (const fake::Sent& sent : fake::sent) {
        if (header_of(sent) != hotel::packets::out::NEW_USER_IDENTITY) continue;
        BodyReader r{sent.bytes};
        CHECK(r.i32() == 1 && r.at_end());
    }
    end({23});
}

void user_data_request_before_login_is_ignored() {
    begin();
    CHECK(hotel::on_open(24));
    CHECK(hotel::on_message(24, request_packet(hotel::packets::in::USER_DATA_REQUEST)));
    fake::run_posted();
    CHECK(fake::sent.empty() && fake::closed.empty());
    end({24});
}

void user_data_request_sends_user_data() {
    begin();
    CHECK(login(25, token_for("alice")));
    fake::run_posted();
    fake::sent.clear();
    CHECK(hotel::on_message(25, request_packet(hotel::packets::in::USER_DATA_REQUEST)));
    fake::run_posted();
    CHECK(headers_sent_to(25) == std::vector<uint16_t>{hotel::packets::out::USER_DATA});
    const hotel::User* alice = hotel::g_users.find_by_username("alice");
    CHECK(alice != nullptr);
    if (fake::sent.size() != 1 || !alice) return end({25});

    // Field order from Nitro's UserInfoDataParser.
    const std::vector<uint8_t>& b = fake::sent[0].bytes;
    CHECK(b.size() >= 4 && size_t(b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]) == b.size() - 4);  // the length prefix
    BodyReader r{b};
    CHECK(r.i32() == alice->id && alice->id > 0);
    CHECK(r.str() == "alice");                      // username
    CHECK(r.str() == alice->look() && !alice->look().empty());  // figure
    CHECK(r.str() == "M");                         // gender
    CHECK(r.str() == alice->motto());                 // motto
    CHECK(r.str() == "alice");                      // real name
    CHECK(r.boolean() == false);                   // direct mail
    CHECK(r.i32() == 0);                           // respects received
    CHECK(r.i32() == 3);                           // respects left to give
    CHECK(r.i32() == 3);                           // pet respects left to give
    CHECK(r.boolean() == false);                   // stream publishing allowed
    CHECK(r.str() == "01-01-1970 00:00:00");       // last access
    CHECK(r.boolean() == false);                   // can change name
    CHECK(r.boolean() == false);                   // safety locked
    CHECK(r.at_end());

    // Asked again, the same user with the same id.
    fake::sent.clear();
    CHECK(hotel::on_message(25, request_packet(hotel::packets::in::USER_DATA_REQUEST)));
    fake::run_posted();
    CHECK(fake::sent.size() == 1 && BodyReader{fake::sent[0].bytes}.i32() == alice->id);
    end({25});
}

void user_ids_differ() {
    begin();
    CHECK(login(26, token_for("carol")));
    CHECK(login(27, token_for("dave")));
    const hotel::User* carol = hotel::g_users.find_by_username("carol");
    const hotel::User* dave = hotel::g_users.find_by_username("dave");
    CHECK(carol && dave && carol->id > 0 && dave->id > 0 && carol->id != dave->id);
    end({26, 27});
}

// The UserPermissions body from the login packets sent to conn: {club level, security level, ambassador}, or {-1, -1, false}.
struct Permissions {
    int32_t club, level;
    bool ambassador;
    bool operator==(const Permissions&) const = default;
};
Permissions permissions_sent_to(int conn) {
    for (const fake::Sent& sent : fake::sent) {
        if (sent.conn != conn || header_of(sent) != hotel::packets::out::USER_PERMISSIONS) continue;
        BodyReader r{sent.bytes};
        Permissions p{r.i32(), r.i32(), r.boolean()};
        if (r.at_end()) return p;
    }
    return {-1, -1, false};
}

void availability_and_ping() {
    begin();
    CHECK(login(30, token_for("alice")));
    fake::run_posted();
    int seen = 0;
    for (const fake::Sent& sent : fake::sent) {
        BodyReader r{sent.bytes};
        if (header_of(sent) == hotel::packets::out::AVAILABILITY_STATUS_MESSAGE) {
            // open, not shutting down, authentic: what Arcturus sends at login
            CHECK(r.boolean() == true && r.boolean() == false && r.boolean() == true && r.at_end());
            seen++;
        } else if (header_of(sent) == hotel::packets::out::PING) {
            CHECK(r.at_end());  // no body
            seen++;
        }
    }
    CHECK(seen == 2);
    end({30});
}

// Every packet the login sends after Ping, decoded the way Nitro reads it.
void rest_of_login_bodies() {
    begin();
    CHECK(login(31, token_for("alice")));  // not alice's first login
    fake::run_posted();
    CHECK(headers_sent_to(31) == login_packets(false));
    int game_accounts = 0;
    for (const fake::Sent& sent : fake::sent) {
        BodyReader r{sent.bytes};
        switch (header_of(sent)) {
            case out::ENABLE_NOTIFICATIONS:
            case out::IS_FIRST_LOGIN_OF_DAY: CHECK(r.boolean() == true && r.at_end()); break;
            case out::USER_ACHIEVEMENT_SCORE: CHECK(r.i32() == 0 && r.at_end()); break;
            case out::MYSTERY_BOX_KEYS: CHECK(r.str().empty() && r.str().empty() && r.at_end()); break;
            case out::BUILDERS_CLUB_EXPIRED:
                CHECK(r.i32() == INT32_MAX && r.i32() == 0 && r.i32() == 100 && r.i32() == INT32_MAX && r.i32() == 0 && r.at_end());
                break;
            case out::CFH_TOPICS: {
                const int32_t categories = r.i32();
                int topics = 0;
                bool first_ok = false;
                for (int32_t i = 0; i < categories && r.ok; i++) {
                    const std::string category = r.str();
                    const int32_t n = r.i32();
                    for (int32_t j = 0; j < n && r.ok; j++, topics++) {
                        const std::string name = r.str();
                        const int32_t id = r.i32();
                        const std::string action = r.str();
                        CHECK(action == "mods" || action == "auto_reply" || action == "auto_ignore");
                        CHECK(name.starts_with(category + "."));
                        if (topics == 0) first_ok = category == "cyber" && name == "cyber.sextalk" && id == 1 && action == "auto_ignore";
                    }
                }
                CHECK(categories == 6 && topics == 32 && first_ok && r.at_end());
                break;
            }
            case out::FAVORITE_ROOMS_COUNT: CHECK(r.i32() == 30 && r.i32() == 0 && r.at_end()); break;
            case out::GAME_CENTER_GAME_LIST: {
                CHECK(r.i32() == 2);
                for (auto [id, name] : {std::pair{0, "snowwar"}, std::pair{3, "basejump"}}) {
                    CHECK(r.i32() == id && r.str() == name);
                    for (int k = 0; k < 4; k++) r.str();  // colours and urls
                }
                CHECK(r.at_end());
                break;
            }
            case out::GAME_CENTER_ACCOUNT_INFO:
                CHECK(r.i32() == (game_accounts == 0 ? 3 : 0) && r.i32() == 100 && r.i32() == 1 && r.at_end());
                game_accounts++;
                break;
            case out::USER_CLUB:
                // Never in club: no days left, response type 1 (login), never a member, VIP as Arcturus sends to everyone
                CHECK(r.str() == "habbo_club" && r.i32() == 0 && r.i32() == 0 && r.i32() == 0 && r.i32() == 1);
                CHECK(r.boolean() == false && r.boolean() == true);
                CHECK(r.i32() == 0 && r.i32() == 0 && r.i32() == 0);
                CHECK(r.i32() == 60 && r.at_end());  // minutes since the last UserClub: each test starts an hour later
                break;
            default: break;
        }
    }
    CHECK(game_accounts == 2);
    end({31});
}

void default_searches_on_first_login_only() {
    begin();
    // Every user slot is taken by now, so alice stands in for a new user.
    hotel::User* alice = hotel::g_users.find_by_username("alice");
    CHECK(alice != nullptr);
    if (!alice) return;
    alice->got_default_saved_searches = false;
    alice->saved_searches.clear();
    CHECK(login(32, token_for("alice")));
    fake::run_posted();
    CHECK(headers_sent_to(32) == login_packets(true));
    for (const fake::Sent& sent : fake::sent) {
        if (header_of(sent) != out::NAVIGATOR_SAVED_SEARCHES) continue;
        BodyReader r{sent.bytes};
        CHECK(r.i32() == 3);
        for (auto [id, code] : {std::pair{1, "official-root"}, std::pair{2, "my"}, std::pair{3, "favorites"}})
            CHECK(r.i32() == id && r.str() == code && r.str().empty() && r.str().empty());
        CHECK(r.at_end());
    }
    CHECK(alice->saved_searches.size() == 3 && alice->saved_searches[1].id == 2 && alice->saved_searches[1].code == "my");
    end({32});
    fake::sent.clear();
    CHECK(login(33, token_for("alice")));
    fake::run_posted();
    CHECK(headers_sent_to(33) == login_packets(false));
    end({33});
}

void new_user_is_a_member() {
    begin();
    CHECK(login(28, token_for("alice")));
    fake::run_posted();
    const hotel::User* alice = hotel::g_users.find_by_username("alice");
    CHECK(alice && alice->rank == &hotel::DEFAULT_RANK && alice->rank->name == "Member");
    CHECK((permissions_sent_to(28) == Permissions{0, 1, false}));
    end({28});
}

void permissions_follow_the_rank() {
    begin();
    hotel::User* carol = hotel::g_users.find_by_username("carol");  // logged in by an earlier test
    CHECK(carol != nullptr);
    if (!carol) return;
    carol->rank = hotel::find_rank(7);
    CHECK(login(29, token_for("carol")));
    fake::run_posted();
    CHECK((permissions_sent_to(29) == Permissions{0, 7, true}));
    carol->rank = &hotel::DEFAULT_RANK;
    end({29});
}

// The UserClub body sent to conn: {days, response type, ever member, past VIP days, minutes left}, or all -1.
struct Club {
    int32_t days, response;
    bool ever;
    int32_t past_days, minutes;
    bool operator==(const Club&) const = default;
};
Club club_sent_to(int conn) {
    for (const fake::Sent& sent : fake::sent) {
        if (sent.conn != conn || header_of(sent) != out::USER_CLUB) continue;
        BodyReader r{sent.bytes};
        if (r.str() != "habbo_club") break;
        Club c{};
        c.days = r.i32();
        r.i32(), r.i32();
        c.response = r.i32();
        c.ever = r.boolean();
        r.boolean(), r.i32();
        c.past_days = r.i32();
        c.minutes = r.i32();
        r.i32();
        if (r.at_end()) return c;
    }
    return {-1, -1, false, -1, -1};
}

void club_period_arithmetic() {
    hotel::inventory::ClubComponent club;
    CHECK(!club.active(1000) && club.past_s(1000) == 0 && !club.remove(10, 1000));
    club.add(100, 1000);
    CHECK(club.active(1050) && club.current(1050)->remaining_s(1050) == 50 && club.past_s(1050) == 50);
    club.add(100, 1050);  // extends the same period
    CHECK(club.periods().size() == 1 && club.current(1050)->remaining_s(1050) == 150);
    CHECK(club.remove(50, 1050) && club.current(1050)->remaining_s(1050) == 100);
    CHECK(!club.expire(1100) && club.expire(1150) && !club.active(1150) && !club.expire(1200));
    CHECK(club.past_s(2000) == 150);
    club.add(86400 * 3, 2000);  // a new period
    CHECK(club.periods().size() == 2 && club.past_s(2000) == 150);
    CHECK(club.remove(-1, 2010) && !club.active(2010) && club.past_s(5000) == 160);
}

void club_shows_in_userclub_and_permissions() {
    begin();
    hotel::User* dave = hotel::g_users.find_by_username("dave");  // logged in by an earlier test
    CHECK(dave != nullptr);
    if (!dave) return;
    CHECK(login(34, token_for("dave")));
    fake::run_posted();
    fake::sent.clear();
    const int64_t now_s = fake::now_us / core::US_PER_S;
    dave->inventory.club.add(2 * 86400 + 30, now_s);  // what RCON's modifysubscription does
    hotel::club_changed(*dave, now_s);
    fake::run_posted();
    CHECK(headers_sent_to(34) == (std::vector<uint16_t>{out::USER_CLUB, out::USER_PERMISSIONS}));
    CHECK((club_sent_to(34) == Club{2, 0, false, 0, 2 * 24 * 60 + 1}));  // minutes round up
    CHECK((permissions_sent_to(34) == Permissions{2, 1, false}));

    // Expiry, from housekeeping: one more second than the period has
    fake::sent.clear();
    fake::now_us += (2 * 86400 + 30) * core::US_PER_S;
    hotel::housekeeping(fake::now_us);
    fake::run_posted();
    CHECK(headers_sent_to(34) == (std::vector<uint16_t>{out::USER_CLUB, out::USER_PERMISSIONS}));
    CHECK((club_sent_to(34) == Club{0, 0, true, 2, 0}));
    CHECK((permissions_sent_to(34) == Permissions{0, 1, false}));
    fake::sent.clear();
    hotel::housekeeping(fake::now_us);  // only once
    fake::run_posted();
    CHECK(headers_sent_to(34).empty());
    end({34});

    // Under a day left still counts as one day; the login's UserClub has response type 1
    begin();
    dave->inventory.club.add(90, fake::now_us / core::US_PER_S);
    CHECK(login(35, token_for("dave")));
    fake::run_posted();
    CHECK((club_sent_to(35) == Club{1, 1, true, 2, 2}));
    CHECK((permissions_sent_to(35) == Permissions{2, 1, false}));
    dave->inventory.club.remove(-1, fake::now_us / core::US_PER_S);
    end({35});
}

void achievements_from_redis() {
    using core::resp::Reply;
    auto bulk = [](std::string s) { return Reply{Reply::Type::Bulk, std::move(s), 0, {}}; };
    Reply hash{Reply::Type::Array, "", 0,
               {bulk("ACH_Login"), bulk("7|identity|1:1:10:0:10,2:3:20:0:20,3:10:30:5:30"), bulk("RoomBuilder"), bulk("9|room_builder|1:5:0:0:0"),
                bulk("Broken"), bulk("1|games|1:x:0:0:0"), bulk("Short"), bulk("1|games|1:1:0:0"), bulk("Trailing"), bulk("1|games|1:1:0:0:0,"),
                bulk("NoLevels"), bulk("1|games|"), bulk("NoCategory"), bulk("1||1:1:0:0:0"), bulk("NoId"), bulk("|games|1:1:0:0:0"),
                bulk("Old"), bulk("1:1,2:3")}};
    std::vector<hotel::Achievement> list;
    CHECK(hotel::read_achievements(hash, list));
    CHECK(list.size() == 2);  // the malformed ones left out
    if (list.size() != 2) return;
    CHECK(list[0].id == 7 && list[0].name == "ACH_Login" && list[0].category == "identity");
    CHECK(list[1].id == 9 && list[1].name == "RoomBuilder" && list[1].category == "room_builder");
    std::vector<hotel::AchievementLevel> levels;
    CHECK(hotel::for_each_level(list[0].levels, [&](const hotel::AchievementLevel& l) { levels.push_back(l); }) == 3);
    CHECK(levels.size() == 3 && levels[2].level == 3 && levels[2].progress == 10 && levels[2].reward_amount == 30 &&
          levels[2].reward_type == 5 && levels[2].points == 30);
    CHECK(!hotel::read_achievements(bulk("x"), list));
    CHECK(!hotel::read_achievements(Reply{Reply::Type::Array, "", 0, {bulk("odd")}}, list));
    static_assert(hotel::badge_name("ACH_Login") == "Login" && hotel::badge_name("Login") == "Login");

    // InventoryAchievements, as Nitro reads it: the name without ACH_, the number of levels, then level, progress pairs
    std::vector<uint8_t> bytes(256);
    hotel::Writer w{std::span<uint8_t>(bytes)};
    CHECK(hotel::InventoryAchievementsComposer{list}.compose(w));
    bytes.resize(w.size());
    BodyReader r{bytes};
    CHECK(r.i32() == 2);
    CHECK(r.str() == "Login" && r.i32() == 3 && r.i32() == 1 && r.i32() == 1 && r.i32() == 2 && r.i32() == 3 && r.i32() == 3 && r.i32() == 10);
    CHECK(r.str() == "RoomBuilder" && r.i32() == 1 && r.i32() == 1 && r.i32() == 5 && r.at_end());
}

// One AchievementList entry, in Nitro's AchievementData order.
struct ListEntry {
    int32_t id, level;
    std::string badge;
    int32_t start, needed, reward, reward_type, progress;
    bool final_level;
    std::string category, sub;
    int32_t level_count, display;
    bool operator==(const ListEntry&) const = default;
};
ListEntry read_entry(BodyReader& r) {
    ListEntry e;
    e.id = r.i32();
    e.level = r.i32();
    e.badge = r.str();
    e.start = r.i32();
    e.needed = r.i32();
    e.reward = r.i32();
    e.reward_type = r.i32();
    e.progress = r.i32();
    e.final_level = r.boolean();
    e.category = r.str();
    e.sub = r.str();
    e.level_count = r.i32();
    e.display = r.i32();
    return e;
}

// AchievementList for one achievement, three levels, at several progresses, against what Arcturus's AchievementListComposer sends.
void achievement_list_follows_progress() {
    const hotel::Achievement ach{.id = 7, .name = "Login", .category = "identity", .levels = "1:5:10:0:10,2:8:20:0:20,3:15:30:4:30"};
    hotel::User u;
    auto entry_at = [&](int32_t progress) {
        u.achievements.clear();
        if (progress >= 0) u.achievements.push_back({7, progress});
        std::vector<uint8_t> bytes(256);
        hotel::Writer w{std::span<uint8_t>(bytes)};
        CHECK((hotel::AchievementListComposer{u, std::span(&ach, 1)}.compose(w)));
        bytes.resize(w.size());
        BodyReader r{bytes};
        CHECK(r.i32() == 1);
        const ListEntry e = read_entry(r);
        CHECK(r.str().empty() && r.at_end());  // the default category
        return e;
    };
    // Not started: working on level 1
    CHECK((entry_at(-1) == ListEntry{7, 1, "ACH_Login1", 0, 5, 10, 0, 0, false, "identity", "", 3, 0}));
    CHECK((entry_at(0) == ListEntry{7, 1, "ACH_Login1", 0, 5, 10, 0, 0, false, "identity", "", 3, 0}));
    CHECK((entry_at(4) == ListEntry{7, 1, "ACH_Login1", 0, 5, 10, 0, 4, false, "identity", "", 3, 0}));
    // Level 1 done (5 reached): working on level 2, from 5 to 8
    CHECK((entry_at(6) == ListEntry{7, 2, "ACH_Login2", 5, 8, 20, 0, 6, false, "identity", "", 3, 0}));
    CHECK((entry_at(8) == ListEntry{7, 3, "ACH_Login3", 8, 15, 30, 4, 8, false, "identity", "", 3, 0}));
    // The last level reached: no next level, achieved
    CHECK((entry_at(15) == ListEntry{7, 3, "ACH_Login3", 15, -1, -1, -1, 15, true, "identity", "", 3, 1}));
    CHECK((entry_at(99) == ListEntry{7, 3, "ACH_Login3", 15, -1, -1, -1, 99, true, "identity", "", 3, 1}));
}

// Arcturus's progressAchievement, step by step, for an online user: the packets each step sends, and the badge, score and currency.
void progressing_an_achievement() {
    begin();
    hotel::User* dave = hotel::g_users.find_by_username("dave");
    CHECK(dave != nullptr);
    if (!dave) return;
    CHECK(login(38, token_for("dave")));
    fake::run_posted();
    const hotel::Achievement ach{.id = 40, .name = "Chef", .category = "games", .levels = "1:2:10:0:5,2:5:20:105:15,3:9:0:0:25"};
    const int32_t score = dave->achievement_score;
    auto step = [&](int32_t amount, hotel::Progressed expected, std::vector<uint16_t> packets) {
        fake::sent.clear();
        CHECK(hotel::progress_achievement(*dave, ach, amount) == expected);
        fake::run_posted();
        CHECK(headers_sent_to(38) == packets);
    };
    using P = hotel::Progressed;
    // 1 of 2: progress only. The AchievementProgress body: working on level 1
    step(1, P::Progress, {out::ACHIEVEMENT_PROGRESS});
    if (!fake::sent.empty()) {
        BodyReader r{fake::sent[0].bytes};
        CHECK((read_entry(r) == ListEntry{40, 1, "ACH_Chef1", 0, 2, 10, 0, 1, false, "games", "", 3, 0}) && r.at_end());
    }
    // 2: level 1 reached. A new badge, score +5, 10 of currency 0
    step(1, P::LevelUp, {out::ACHIEVEMENT_PROGRESS, out::ACHIEVEMENT_UNLOCKED, out::ADD_USER_BADGE, out::ADD_HABBO_ITEM, out::USER_POINTS});
    const hotel::inventory::Badge* badge = dave->inventory.badges.find("ach_chef1");  // case ignored
    CHECK(badge && badge->code == "ACH_Chef1");
    const int32_t badge_id = badge ? badge->id : -1;
    CHECK(dave->achievement_score == score + 5 && dave->currency(0) == 10);
    for (const fake::Sent& s : fake::sent) {
        BodyReader r{s.bytes};
        switch (header_of(s)) {
            case out::ACHIEVEMENT_PROGRESS:  // now working on level 2, from 2 to 5
                CHECK((read_entry(r) == ListEntry{40, 2, "ACH_Chef2", 2, 5, 20, 105, 2, false, "games", "", 3, 0}) && r.at_end());
                break;
            case out::ACHIEVEMENT_UNLOCKED:
                CHECK(r.i32() == 40 && r.i32() == 1 && r.i32() == 144 && r.str() == "ACH_Chef1" && r.i32() == 10 && r.i32() == 0);
                CHECK(r.i32() == 0 && r.i32() == 10 && r.i32() == 21 && r.str().empty() && r.str() == "GAMES" && r.boolean() && r.at_end());
                break;
            case out::ADD_USER_BADGE: CHECK(r.i32() == badge_id && r.str() == "ACH_Chef1" && r.at_end()); break;
            case out::ADD_HABBO_ITEM: CHECK(r.i32() == 1 && r.i32() == 4 && r.i32() == 1 && r.i32() == badge_id && r.at_end()); break;
            case out::USER_POINTS: CHECK(r.i32() == 10 && r.i32() == 10 && r.i32() == 0 && r.at_end()); break;
            default: break;
        }
    }
    // 5: level 2. The same badge renamed (no AddUserBadge), 20 of currency 105
    step(3, P::LevelUp, {out::ACHIEVEMENT_PROGRESS, out::ACHIEVEMENT_UNLOCKED, out::ADD_HABBO_ITEM, out::USER_POINTS});
    CHECK(dave->inventory.badges.find("ACH_Chef1") == nullptr && dave->inventory.badges.find("ACH_Chef2") &&
          dave->inventory.badges.find("ACH_Chef2")->id == badge_id && dave->inventory.badges.badges().size() == 1);
    CHECK(dave->achievement_score == score + 20 && dave->currency(105) == 20 && dave->currency(0) == 10);
    for (const fake::Sent& s : fake::sent) {
        BodyReader r{s.bytes};
        if (header_of(s) == out::ACHIEVEMENT_UNLOCKED)
            CHECK(r.i32() == 40 && r.i32() == 2 && r.i32() == 144 && r.str() == "ACH_Chef2" && r.i32() == 20 && r.i32() == 105 &&
                  r.i32() == 0 && r.i32() == 10 && r.i32() == 21 && r.str() == "ACH_Chef1");
    }
    // Past the last level in one go (5 + 10): level 3, no reward (amount 0), so no UserPoints
    step(10, P::LevelUp, {out::ACHIEVEMENT_PROGRESS, out::ACHIEVEMENT_UNLOCKED, out::ADD_HABBO_ITEM});
    CHECK(dave->achievement_score == score + 45 && dave->achievement_progress(40) == 15);
    if (!fake::sent.empty()) {  // at the last level: target is level 3, no next level, achieved
        BodyReader r{fake::sent[0].bytes};
        CHECK((read_entry(r) == ListEntry{40, 3, "ACH_Chef3", 9, 0, 0, 0, 15, true, "games", "", 3, 0}) && r.at_end());
    }
    // Done: nothing changes, nothing is sent
    step(1, P::AlreadyDone, {});
    CHECK(dave->achievement_progress(40) == 15);
    end({38});
}

void request_credits() {
    begin();
    CHECK(login(39, token_for("dave")));
    fake::run_posted();
    hotel::User* dave = hotel::g_users.find_by_username("dave");
    CHECK(dave != nullptr);
    if (!dave) return end({39});
    dave->add_currency(5, 7);
    fake::sent.clear();
    CHECK(hotel::on_message(39, request_packet(hotel::packets::in::REQUEST_CREDITS)));
    fake::run_posted();
    CHECK(headers_sent_to(39) == (std::vector<uint16_t>{out::USER_CREDITS, out::USER_CURRENCY}));
    if (fake::sent.size() == 2) {
        BodyReader credits{fake::sent[0].bytes};
        CHECK(credits.str() == std::to_string(dave->credits) + ".0" && credits.at_end());
        BodyReader r{fake::sent[1].bytes};
        CHECK(r.i32() == int32_t(std::size(hotel::DEFAULT_CURRENCIES)));
        for (int32_t type : hotel::DEFAULT_CURRENCIES)  // every type, 0 when the user has none, as Arcturus
            CHECK(r.i32() == type && r.i32() == dave->currency(type));
        CHECK(r.at_end());
    }
    CHECK(dave->currency(5) >= 7 && dave->currency(104) == 0);
    end({39});
}

void request_achievements() {
    begin();
    CHECK(hotel::on_open(36));
    CHECK(hotel::on_message(36, request_packet(hotel::packets::in::REQUEST_ACHIEVEMENTS)));  // before login: ignored
    fake::run_posted();
    CHECK(fake::sent.empty() && fake::closed.empty());
    end({36});

    // Redis is not started here: the list is sent empty, with its default category
    begin();
    CHECK(login(37, token_for("alice")));
    fake::run_posted();
    fake::sent.clear();
    CHECK(hotel::on_message(37, request_packet(hotel::packets::in::REQUEST_ACHIEVEMENTS)));
    fake::run_posted();
    CHECK(headers_sent_to(37) == std::vector<uint16_t>{out::ACHIEVEMENT_LIST});
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 0 && r.str().empty() && r.at_end());
    }
    end({37});
}

void rank_table() {
    CHECK(std::size(hotel::RANKS) == 7);
    CHECK(hotel::find_rank(0) == nullptr && hotel::find_rank(8) == nullptr);
    const hotel::Rank* admin = hotel::find_rank(7);
    CHECK(admin && admin->name == "Administrator" && admin->level == 7 && admin->has_prefix() && admin->prefix_color == "#A1A1A1");
    CHECK(!hotel::DEFAULT_RANK.has_prefix() && hotel::DEFAULT_RANK.ambassador == hotel::Access::No);
    for (const hotel::Rank& r : hotel::RANKS) CHECK(r.ambassador == (r.id == 7 ? hotel::Access::Yes : hotel::Access::No));
    static_assert(hotel::find_rank(3)->name == "X");  // usable at compile time
}

void access_values() {
    using hotel::Access;
    CHECK(!hotel::allowed(Access::No, false) && !hotel::allowed(Access::No, true));
    CHECK(hotel::allowed(Access::Yes, false) && hotel::allowed(Access::Yes, true));
    CHECK(!hotel::allowed(Access::OwnRoom, false) && hotel::allowed(Access::OwnRoom, true));
}

}  // namespace

void friend_graph() {
    // A store of its own: the graph only needs the users it is given.
    static hotel::UserStore store;
    const int32_t a = store.add("fg_a")->id, b = store.add("fg_b")->id, c = store.add("fg_c")->id;
    hotel::FriendGraph g{store};
    using hotel::Relation;

    CHECK(g.befriend(a, b) && g.befriend(c, a));
    CHECK(!g.befriend(b, a) && !g.befriend(a, a) && !g.befriend(a, 999) && !g.befriend(a, -1));  // again, self, no such users
    CHECK(g.are_friends(b, a) && !g.are_friends(b, c));
    CHECK(g.friend_count(a) == 2 && g.friend_count(b) == 1 && g.friend_count(c) == 1);

    // Each side picks its own relation.
    CHECK(g.set_relation(a, b, Relation::Heart) && g.set_relation(b, a, Relation::Bobba));
    CHECK(g.relation(a, b) == Relation::Heart && g.relation(b, a) == Relation::Bobba && g.relation(a, c) == Relation::None);
    CHECK(!g.set_relation(b, c, Relation::Smile) && g.relation(b, c) == Relation::None);

    // The view resolves the friends' Users: a change to one shows without touching the graph.
    std::vector<std::string> names;
    for (const hotel::FriendRef f : g.friends_of(a)) names.push_back(f.user().username());
    CHECK(names == (std::vector<std::string>{"fg_b", "fg_c"}));  // oldest friendship first
    store.find_by_id(b)->set_motto("a much longer motto than the empty one, so the string has to reallocate");
    for (const hotel::FriendRef f : g.friends_of(a))
        if (f.id() == b) CHECK(f.user().motto().starts_with("a much longer") && f.relation() == Relation::Heart);

    CHECK(g.unfriend(b, a) && !g.unfriend(a, b) && g.friend_count(a) == 1 && g.relation(a, b) == Relation::None);
    CHECK(g.befriend(b, c));
    g.remove_user(c);
    CHECK(g.friend_count(a) == 0 && g.friend_count(b) == 0 && g.friend_count(c) == 0);
    CHECK(std::ranges::empty(g.friends_of(a)));

    // Requests: one per pair, whichever way, and none between friends.
    const int32_t d = store.add("fg_d")->id;
    CHECK(g.request_friendship(b, a) && g.request_friendship(c, a) && g.request_friendship(a, d));
    CHECK(!g.request_friendship(b, a) && !g.request_friendship(a, b) && !g.request_friendship(a, a) && !g.request_friendship(a, 999));
    CHECK(g.befriend(b, d) && !g.request_friendship(d, b));
    CHECK(g.has_request(b, a) && !g.has_request(a, b));
    CHECK(std::ranges::equal(g.requests_to(a), std::vector<int32_t>{b, c}) && std::ranges::equal(g.requests_to(d), std::vector<int32_t>{a}));
    CHECK(std::ranges::empty(g.requests_to(b)));
    // A removed user's requests go, sent and received, along with their friendships; the others stay.
    g.remove_user(a);
    CHECK(std::ranges::empty(g.requests_to(a)) && std::ranges::empty(g.requests_to(d)) && !g.has_request(b, a) && !g.has_request(c, a));
    CHECK(g.are_friends(b, d) && g.request_friendship(c, b) && std::ranges::equal(g.requests_to(b), std::vector<int32_t>{c}));
    // Becoming friends answers the request between them, whichever way it went, and only that one.
    const int32_t e = store.add("fg_e")->id;
    CHECK(g.request_friendship(e, d) && g.befriend(b, c) && std::ranges::empty(g.requests_to(b)) && g.has_request(e, d));
    CHECK(g.befriend(e, d) && !g.has_request(e, d) && std::ranges::empty(g.requests_to(d)));
}

void request_friends_init() {
    begin();
    CHECK(login(40, token_for("erin")));
    CHECK(login(41, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = hotel::g_users.find_by_username("erin");
    hotel::User* frank = hotel::g_users.find_by_username("frank");
    CHECK(erin && frank);
    if (!erin || !frank) return end({40, 41});

    // No friends: MessengerInit, then one empty page with 0 pages in all, as Arcturus.
    fake::sent.clear();
    CHECK(hotel::on_message(40, request_packet(hotel::packets::in::REQUEST_FRIENDS_INIT)));
    fake::run_posted();
    CHECK(headers_sent_to(40) == (std::vector<uint16_t>{out::MESSENGER_INIT, out::FRIENDS}));
    if (fake::sent.size() == 2) {
        BodyReader init{fake::sent[0].bytes};
        CHECK(init.i32() == hotel::MAXIMUM_FRIENDS && init.i32() == 1337 && init.i32() == hotel::MAXIMUM_FRIENDS_HC);
        CHECK(init.i32() == 0 && init.at_end());  // no categories
        BodyReader friends{fake::sent[1].bytes};
        CHECK(friends.i32() == 0 && friends.i32() == 0 && friends.i32() == 0 && friends.at_end());
    }

    CHECK(hotel::g_friends.befriend(erin->id, frank->id));
    CHECK(hotel::g_friends.set_relation(erin->id, frank->id, hotel::Relation::Smile));
    frank->set_motto("hi");
    frank->set_gender("F");
    for (const bool online : {true, false}) {
        frank->set_online(online);
        fake::run_posted();  // the change goes to Erin as UpdateFriend first (see user_changes_reach_friends)
        fake::sent.clear();
        CHECK(hotel::on_message(40, request_packet(hotel::packets::in::REQUEST_FRIENDS_INIT)));
        fake::run_posted();
        CHECK(headers_sent_to(40) == (std::vector<uint16_t>{out::MESSENGER_INIT, out::FRIENDS}));
        if (fake::sent.size() != 2) continue;
        BodyReader r{fake::sent[1].bytes};
        CHECK(r.i32() == 1 && r.i32() == 0 && r.i32() == 1);  // pages, page, friends
        CHECK(r.i32() == frank->id && r.str() == "frank" && r.i32() == 1);  // id, name, gender: 1 for F
        CHECK(r.boolean() == online && r.boolean() == false);  // online, in a room
        CHECK(r.str() == (online ? frank->look() : ""));  // the look only while online
        CHECK(r.i32() == 0 && r.str() == "hi" && r.str().empty() && r.str().empty());  // category, motto, last seen, real name
        CHECK(!r.boolean() && !r.boolean() && !r.boolean());
        CHECK(r.ok && r.pos + 2 == r.b.size() && r.b[r.pos] == 0 && r.b[r.pos + 1] == 2);  // int16 relation: Smile
    }
    hotel::g_friends.remove_user(erin->id);
    end({40, 41});
}

void get_friend_requests() {
    begin();
    CHECK(hotel::on_open(42));
    CHECK(hotel::on_message(42, request_packet(hotel::packets::in::FRIEND_REQUESTS)));  // before login: ignored
    fake::run_posted();
    CHECK(fake::sent.empty() && fake::closed.empty());
    end({42});

    begin();
    CHECK(login(43, token_for("erin")));
    CHECK(login(44, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = hotel::g_users.find_by_username("erin");
    hotel::User* frank = hotel::g_users.find_by_username("frank");
    hotel::User* alice = hotel::g_users.find_by_username("alice");
    hotel::User* dave = hotel::g_users.find_by_username("dave");  // logged in by earlier tests
    CHECK(erin && frank && alice && dave);
    if (!erin || !frank || !alice || !dave) return end({43, 44});

    const auto requests_sent = [] {
        fake::sent.clear();
        CHECK(hotel::on_message(43, request_packet(hotel::packets::in::FRIEND_REQUESTS)));
        fake::run_posted();
        CHECK(headers_sent_to(43) == std::vector<uint16_t>{out::LOAD_FRIEND_REQUESTS});
    };
    requests_sent();
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 0 && r.i32() == 0 && r.at_end());
    }

    // Erin got two, oldest first; the one she sent is not hers to answer.
    CHECK(hotel::g_friends.request_friendship(frank->id, erin->id) && hotel::g_friends.request_friendship(alice->id, erin->id));
    CHECK(hotel::g_friends.request_friendship(erin->id, dave->id));
    frank->set_online(false);  // the look is sent anyway, as Arcturus
    requests_sent();
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 2 && r.i32() == 2);
        CHECK(r.i32() == frank->id && r.str() == "frank" && r.str() == frank->look());
        CHECK(r.i32() == alice->id && r.str() == "alice" && r.str() == alice->look() && r.at_end());
    }
    hotel::g_friends.remove_user(erin->id);
    end({43, 44});
}

// An UpdateFriend body with one update: {action, id, online, look, motto, relation}, or action -2 when it is not one.
struct FriendUpdate {
    int32_t action = -2, id = 0;
    bool online = false;
    std::string look, motto;
    int16_t relation = -1;
};
FriendUpdate read_friend_update(const fake::Sent& s) {
    FriendUpdate u;
    BodyReader r{s.bytes};
    if (header_of(s) != out::UPDATE_FRIEND || r.i32() != 0 || r.i32() != 1) return u;
    u.action = r.i32();
    u.id = r.i32();
    if (u.action == -1) return r.at_end() ? u : FriendUpdate{};
    r.str(), r.i32();  // name, gender
    u.online = r.boolean();
    r.boolean();  // in a room
    u.look = r.str();
    r.i32();  // category
    u.motto = r.str();
    r.str(), r.str(), r.boolean(), r.boolean(), r.boolean();
    if (!r.ok || r.pos + 2 != r.b.size()) return FriendUpdate{};
    u.relation = int16_t(r.b[r.pos] << 8 | r.b[r.pos + 1]);
    return u;
}

void user_changes_reach_friends() {
    hotel::FriendGraph& g = hotel::g_friends;
    begin();
    CHECK(login(47, token_for("erin")));
    CHECK(login(48, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = hotel::g_users.find_by_username("erin");
    hotel::User* frank = hotel::g_users.find_by_username("frank");
    hotel::User* dave = hotel::g_users.find_by_username("dave");
    CHECK(erin && frank && dave);
    if (!erin || !frank || !dave) return end({47, 48});
    CHECK(g.befriend(erin->id, frank->id) && g.set_relation(erin->id, frank->id, hotel::Relation::Heart));
    fake::sent.clear();

    // Two changes in one event: Erin is told once, with both, and her own relation to Frank. Frank is told nothing.
    frank->set_motto("changed motto");
    frank->set_look("hd-180-1.ch-210-66");
    CHECK(fake::sent.empty());  // not before the event is done
    fake::run_posted();
    CHECK(headers_sent_to(47) == std::vector<uint16_t>{out::UPDATE_FRIEND} && headers_sent_to(48).empty());
    if (fake::sent.size() == 1) {
        const FriendUpdate u = read_friend_update(fake::sent[0]);
        CHECK(u.action == 0 && u.id == frank->id && u.online && u.look == "hd-180-1.ch-210-66" && u.motto == "changed motto");
        CHECK(u.relation == 1);  // Heart
    }

    // Setting what is already there is no change; nor is a change nobody's friend can see, or one of a user with no friends.
    fake::sent.clear();
    frank->set_motto("changed motto");
    dave->set_motto("dave's motto");
    fake::run_posted();
    CHECK(fake::sent.empty());

    // Logging out tells friends; an offline friend is told nothing; logging in again tells them.
    hotel::on_closed(47);
    fake::run_posted();
    CHECK(fake::sent.size() == 1 && fake::sent[0].conn == 48);
    if (fake::sent.size() == 1) {
        const FriendUpdate u = read_friend_update(fake::sent[0]);
        CHECK(u.action == 0 && u.id == erin->id && !u.online && u.relation == 0);
    }
    fake::sent.clear();
    frank->set_gender("F");
    fake::run_posted();
    CHECK(fake::sent.empty());
    CHECK(login(49, token_for("erin")));
    fake::run_posted();
    const auto to_frank = headers_sent_to(48);
    CHECK(to_frank == std::vector<uint16_t>{out::UPDATE_FRIEND});
    for (const fake::Sent& sent : fake::sent)
        if (sent.conn == 48) CHECK(read_friend_update(sent).online && read_friend_update(sent).id == erin->id);

    g.remove_user(erin->id);
    frank->set_gender("M");
    frank->set_motto("");
    fake::run_posted();
    end({48, 49});
}

void messenger_packets() {
    namespace in = hotel::packets::in;
    hotel::FriendGraph& g = hotel::g_friends;
    begin();
    CHECK(login(50, token_for("erin")));
    CHECK(login(51, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = hotel::g_users.find_by_username("erin");
    hotel::User* frank = hotel::g_users.find_by_username("frank");
    hotel::User* dave = hotel::g_users.find_by_username("dave");  // offline
    CHECK(erin && frank && dave && !dave->online());
    if (!erin || !frank || !dave) return end({50, 51});
    const auto send_from = [](int conn, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(conn, packet_with(header, body)));
        fake::run_posted();
    };

    // RequestFriend: by name in any case; Frank is told who asked. Asking again, asking oneself: nothing. An unknown name: error 4.
    send_from(50, in::REQUEST_FRIEND, str_body("FRANK"));
    CHECK(g.has_request(erin->id, frank->id) && headers_sent_to(50).empty());
    CHECK(headers_sent_to(51) == std::vector<uint16_t>{out::NEW_FRIEND_REQUEST});
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == erin->id && r.str() == "erin" && r.str() == erin->look() && r.at_end());
    }
    send_from(50, in::REQUEST_FRIEND, str_body("frank"));
    CHECK(fake::sent.empty());
    send_from(50, in::REQUEST_FRIEND, str_body("erin"));
    CHECK(fake::sent.empty());
    send_from(50, in::REQUEST_FRIEND, str_body("nobody"));
    CHECK(headers_sent_to(50) == std::vector<uint16_t>{out::FRIEND_REQUEST_ERROR});
    send_from(51, in::ACCEPT_FRIEND_REQUESTS, ids_body({erin->id}));
    CHECK(g.are_friends(erin->id, frank->id));

    // ChangeRelation: Erin's pick for Frank, sent back to her; out of range or a non-friend: nothing.
    std::vector<uint8_t> rel;
    put_i32(rel, frank->id), put_i32(rel, 2);
    send_from(50, in::CHANGE_RELATION, rel);
    CHECK(g.relation(erin->id, frank->id) == hotel::Relation::Smile && g.relation(frank->id, erin->id) == hotel::Relation::None);
    CHECK(fake::sent.size() == 1 && fake::sent[0].conn == 50);
    if (fake::sent.size() == 1) {
        const FriendUpdate u = read_friend_update(fake::sent[0]);
        CHECK(u.action == 0 && u.id == frank->id && u.relation == 2);
    }
    rel.clear(), put_i32(rel, frank->id), put_i32(rel, 7);
    send_from(50, in::CHANGE_RELATION, rel);
    rel.clear(), put_i32(rel, dave->id), put_i32(rel, 1);
    send_from(50, in::CHANGE_RELATION, rel);
    CHECK(fake::sent.empty() && g.relation(erin->id, frank->id) == hotel::Relation::Smile);

    // FriendPrivateMessage: to an online friend, at most one per 750 ms; cut at 255 bytes, not inside a character.
    const auto message = [](int32_t to, std::string_view text) {
        std::vector<uint8_t> b;
        put_i32(b, to);
        put_str(b, text);
        return b;
    };
    send_from(50, in::FRIEND_PRIVATE_MESSAGE, message(frank->id, "hello"));
    CHECK(headers_sent_to(51) == std::vector<uint16_t>{out::FRIEND_CHAT_MESSAGE} && headers_sent_to(50).empty());
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == erin->id && r.str() == "hello" && r.i32() == 0 && r.at_end());
    }
    send_from(50, in::FRIEND_PRIVATE_MESSAGE, message(frank->id, "too soon"));
    CHECK(fake::sent.empty());
    fake::now_us += core::US_PER_S;
    std::string long_text(254, 'a');
    long_text += "\xC3\xA9\xC3\xA9";  // two 2-byte characters: the first would straddle byte 255
    send_from(50, in::FRIEND_PRIVATE_MESSAGE, message(frank->id, long_text));
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == erin->id && r.str() == std::string(254, 'a'));
    }
    fake::now_us += core::US_PER_S;
    send_from(50, in::FRIEND_PRIVATE_MESSAGE, message(dave->id, "not a friend"));
    CHECK(fake::sent.empty());

    // SearchUser: names starting with the term, spaces out and any case; friends (names containing it) in the first list.
    const auto search = [&](std::string_view term) {
        send_from(50, in::SEARCH_USER, str_body(term));
        std::vector<std::vector<std::pair<std::string, std::string>>> lists;  // per list: name, look
        if (fake::sent.size() != 1 || header_of(fake::sent[0]) != out::USER_SEARCH_RESULT) return lists;
        BodyReader r{fake::sent[0].bytes};
        for (int l = 0; l < 2; l++) {
            lists.emplace_back();
            for (int32_t n = r.i32(); n > 0 && r.ok; n--) {
                r.i32();
                std::string name = r.str();
                r.str(), r.boolean(), r.boolean(), r.str(), r.i32();
                lists.back().emplace_back(name, r.str());
                r.str();
            }
        }
        CHECK(r.at_end());
        return lists;
    };
    auto found = search("Fr");
    CHECK(found.size() == 2 && found[0] == (std::vector<std::pair<std::string, std::string>>{{"frank", frank->look()}}) && found[1].empty());
    found = search(" DA ve");
    CHECK(found.size() == 2 && found[0].empty() && found[1] == (std::vector<std::pair<std::string, std::string>>{{"dave", ""}}));
    found = search("   ");
    CHECK(found.empty());  // nothing to search for: no answer

    // RemoveFriends: Erin's answer lists every id she sent; Frank, online, is told she is gone.
    send_from(50, in::REMOVE_FRIENDS, ids_body({frank->id, 999}));
    CHECK(!g.are_friends(erin->id, frank->id));
    CHECK(headers_sent_to(50) == std::vector<uint16_t>{out::UPDATE_FRIEND} && headers_sent_to(51) == std::vector<uint16_t>{out::UPDATE_FRIEND});
    for (const fake::Sent& sent : fake::sent) {
        BodyReader r{sent.bytes};
        if (sent.conn == 50)
            CHECK(r.i32() == 0 && r.i32() == 2 && r.i32() == -1 && r.i32() == frank->id && r.i32() == -1 && r.i32() == 999 && r.at_end());
        else
            CHECK(r.i32() == 0 && r.i32() == 1 && r.i32() == -1 && r.i32() == erin->id && r.at_end());
    }

    g.remove_user(erin->id);
    end({50, 51});
}

void room_categories_from_redis() {
    using core::resp::Reply;
    auto bulk = [](std::string s) { return Reply{Reply::Type::Bulk, std::move(s), 0, {}}; };
    Reply hash{Reply::Type::Array, "", 0,
               {bulk("1"), bulk("1|100|0|0|0|0|caption_save|${navigator.flatcategory.global.BC}"), bulk("8"),
                bulk("7|50|1|1|1|3|caption_save_official|Official | rooms"), bulk("x"), bulk("1|100|0|0|0|0|a|b"), bulk("2"),
                bulk("1|100|2|0|0|0|a|b"), bulk("3"), bulk("1|100|0|0|0|0|no caption")}};
    std::vector<hotel::RoomCategory> cats;
    CHECK(hotel::read_room_categories(hash, cats));
    CHECK(cats.size() == 2);  // the malformed ones left out
    if (cats.size() != 2) return;
    CHECK(cats[0].id == 8 && cats[1].id == 1);  // highest id first, as Arcturus
    CHECK(cats[0].min_rank == 7 && cats[0].max_user_count == 50 && cats[0].can_trade && cats[0].official && cats[0].list_type == 1 &&
          cats[0].order == 3 && cats[0].caption_save == "caption_save_official" && cats[0].caption == "Official | rooms");
    CHECK(!hotel::read_room_categories(bulk("x"), cats));

    // As Nitro reads it: a "${...}" caption goes as the key only; any other also as the global key.
    std::vector<uint8_t> buf(512);
    hotel::Writer w(buf);
    CHECK(hotel::RoomCategoriesComposer{cats}.compose(w));
    buf.resize(w.size());
    BodyReader r{buf};
    CHECK(r.i32() == 2);
    CHECK(r.i32() == 8 && r.str() == "Official | rooms" && r.boolean() && !r.boolean() && r.str() == "Official | rooms");
    CHECK(r.str() == "Official | rooms" && !r.boolean());
    CHECK(r.i32() == 1 && r.str() == "${navigator.flatcategory.global.BC}" && r.boolean() && !r.boolean());
    CHECK(r.str() == "${navigator.flatcategory.global.BC}" && r.str().empty() && !r.boolean() && r.at_end());
}

void navigator_window() {
    namespace in = hotel::packets::in;
    begin();
    CHECK(hotel::on_open(53));
    CHECK(hotel::on_message(53, request_packet(in::REQUEST_NAVIGATOR_INIT)));  // before login: ignored
    fake::run_posted();
    CHECK(fake::sent.empty());
    end({53});

    begin();
    CHECK(login(54, token_for("erin")));
    fake::run_posted();
    hotel::User* erin = hotel::g_users.find_by_username("erin");
    CHECK(erin != nullptr);
    if (!erin) return end({54});
    const auto send_from = [](uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(54, packet_with(header, body)));
        fake::run_posted();
    };

    // Init: settings (the defaults), views, lifted rooms, collapsed lists, saved searches, event categories.
    send_from(in::REQUEST_NAVIGATOR_INIT, {});
    CHECK(headers_sent_to(54) == (std::vector<uint16_t>{out::NEW_NAVIGATOR_SETTINGS, out::NEW_NAVIGATOR_META_DATA,
                                                       out::NEW_NAVIGATOR_LIFTED_ROOMS, out::NEW_NAVIGATOR_COLLAPSED_CATEGORIES,
                                                       out::NAVIGATOR_SAVED_SEARCHES, out::NEW_NAVIGATOR_EVENT_CATEGORIES}));
    if (fake::sent.size() == 6) {
        BodyReader settings{fake::sent[0].bytes};
        CHECK(settings.i32() == 100 && settings.i32() == 100 && settings.i32() == 425 && settings.i32() == 535);
        CHECK(!settings.boolean() && settings.i32() == 0 && settings.at_end());
        BodyReader views{fake::sent[1].bytes};
        CHECK(views.i32() == 4 && views.str() == "official_view" && views.i32() == 0 && views.str() == "hotel_view");
        BodyReader lifted{fake::sent[2].bytes};
        CHECK(lifted.i32() == 0 && lifted.at_end());
        BodyReader collapsed{fake::sent[3].bytes};
        CHECK(collapsed.i32() == 46 && collapsed.str() == "new_ads");
        BodyReader events{fake::sent[5].bytes};
        CHECK(events.i32() == 11 && events.i32() == 1 && events.str() == "Hottest Events" && !events.boolean());
        CHECK(events.i32() == 2 && events.str() == "Parties & Music" && events.boolean());
    }

    // The window's place is kept for the next init.
    std::vector<uint8_t> w;
    for (int32_t v : {10, 20, 300, 400}) put_i32(w, v);
    w.push_back(1);
    put_i32(w, 0);
    send_from(in::NAVIGATOR_SETTINGS_SAVE, w);
    CHECK(fake::sent.empty());
    send_from(in::REQUEST_NAVIGATOR_INIT, {});
    if (!fake::sent.empty()) {
        BodyReader settings{fake::sent[0].bytes};
        CHECK(settings.i32() == 10 && settings.i32() == 20 && settings.i32() == 300 && settings.i32() == 400 && settings.boolean());
    }

    // Collapsing, opening and the list mode of a result list.
    send_from(in::NAVIGATOR_LIST_COLLAPSE, str_body("popular"));
    std::vector<uint8_t> mode = str_body("popular");
    put_i32(mode, 1);
    send_from(in::NAVIGATOR_LIST_MODE, mode);
    send_from(in::NAVIGATOR_LIST_COLLAPSE, str_body("history"));
    send_from(in::NAVIGATOR_LIST_OPEN, str_body("history"));
    CHECK(fake::sent.empty() && erin->navigator_lists.size() == 2);
    if (erin->navigator_lists.size() == 2) {
        CHECK(erin->navigator_lists[0].code == "popular" && erin->navigator_lists[0].collapsed && erin->navigator_lists[0].thumbnails);
        CHECK(erin->navigator_lists[1].code == "history" && !erin->navigator_lists[1].collapsed);
    }

    // Saved searches: added with the next id, cut at 255 characters (not bytes), deleted by id.
    const size_t before = erin->saved_searches.size();
    std::vector<uint8_t> add = str_body("hotel_view");
    std::string filter;
    for (int i = 0; i < 130; i++) filter += "\xC3\xA9";  // 130 two-byte characters, then 140 one-byte: 270 characters, 400 bytes
    filter += std::string(140, 'a');
    put_str(add, filter);
    send_from(in::NAVIGATOR_SAVED_SEARCH_ADD, add);
    CHECK(headers_sent_to(54) == std::vector<uint16_t>{out::NAVIGATOR_SAVED_SEARCHES});
    CHECK(erin->saved_searches.size() == before + 1);
    if (erin->saved_searches.size() == before + 1) {
        const hotel::SavedSearch& added = erin->saved_searches.back();
        CHECK(added.code == "hotel_view" && added.filter.size() == 130 * 2 + 125 && added.id == int32_t(before) + 1);
        std::vector<uint8_t> del;
        put_i32(del, added.id);
        send_from(in::NAVIGATOR_SAVED_SEARCH_DELETE, del);
        CHECK(headers_sent_to(54) == std::vector<uint16_t>{out::NAVIGATOR_SAVED_SEARCHES} && erin->saved_searches.size() == before);
        send_from(in::NAVIGATOR_SAVED_SEARCH_DELETE, del);  // gone already: nothing
        CHECK(fake::sent.empty());
    }

    // Categories: Redis is not started here, so RoomCategories comes empty; event categories need no Redis.
    send_from(in::GET_USER_FLAT_CATS, {});
    CHECK(headers_sent_to(54) == std::vector<uint16_t>{out::ROOM_CATEGORIES});
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 0 && r.at_end());
    }
    send_from(in::GET_USER_EVENT_CATS, {});
    CHECK(headers_sent_to(54) == std::vector<uint16_t>{out::NEW_NAVIGATOR_EVENT_CATEGORIES});

    erin->navigator_lists.clear();
    erin->navigator_window = {};
    end({54});
}

void accept_and_decline_friend_requests() {
    using hotel::packets::in::ACCEPT_FRIEND_REQUESTS;
    using hotel::packets::in::DECLINE_FRIEND_REQUESTS;
    hotel::FriendGraph& g = hotel::g_friends;
    begin();
    CHECK(login(45, token_for("erin")));
    CHECK(login(46, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = hotel::g_users.find_by_username("erin");
    hotel::User* frank = hotel::g_users.find_by_username("frank");
    hotel::User* alice = hotel::g_users.find_by_username("alice");
    hotel::User* dave = hotel::g_users.find_by_username("dave");
    CHECK(erin && frank && alice && dave);
    if (!erin || !frank || !alice || !dave) return end({45, 46});
    frank->set_online(true);  // an earlier test took him offline by hand

    // Frank asked; Erin accepts. Both are told, each about the other; Redis is down, so FriendListSize is left (logged).
    CHECK(g.request_friendship(frank->id, erin->id));
    fake::sent.clear();
    CHECK(hotel::on_message(45, packet_with(ACCEPT_FRIEND_REQUESTS, ids_body({frank->id}))));
    fake::run_posted();
    CHECK(g.are_friends(erin->id, frank->id) && !g.has_request(frank->id, erin->id));
    CHECK(headers_sent_to(45) == std::vector<uint16_t>{out::UPDATE_FRIEND} && headers_sent_to(46) == std::vector<uint16_t>{out::UPDATE_FRIEND});
    for (const fake::Sent& sent : fake::sent) {
        const hotel::User& about = sent.conn == 45 ? *frank : *erin;
        BodyReader r{sent.bytes};
        CHECK(r.i32() == 0 && r.i32() == 1 && r.i32() == 1);  // no categories, one update: added
        CHECK(r.i32() == about.id && r.str() == about.username());
        CHECK(r.i32() == (about.gender() == "M" ? 0 : 1) && r.boolean() == about.online() && !r.boolean());  // gender, online, in a room
        CHECK(r.str() == about.look() && r.i32() == 0 && r.str() == about.motto());  // look, category, motto
        CHECK(r.str().empty() && r.str().empty() && !r.boolean() && !r.boolean() && !r.boolean());
        CHECK(r.ok && r.pos + 2 == r.b.size() && r.b[r.pos] == 0 && r.b[r.pos + 1] == 0);  // relation: none yet
    }

    // Accepting again, accepting a request never made, and accepting one's own request do nothing; an unknown user is an error.
    CHECK(g.request_friendship(erin->id, alice->id));
    fake::sent.clear();
    CHECK(hotel::on_message(45, packet_with(ACCEPT_FRIEND_REQUESTS, ids_body({frank->id, dave->id, alice->id, 999}))));
    fake::run_posted();
    CHECK(g.friend_count(erin->id) == 1 && g.has_request(erin->id, alice->id));
    CHECK(headers_sent_to(45) == std::vector<uint16_t>{out::FRIEND_REQUEST_ERROR} && headers_sent_to(46).empty());
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 0 && r.i32() == 4 && r.at_end());  // target not found
    }

    // A 0 stops the list, as Arcturus.
    CHECK(g.request_friendship(dave->id, erin->id));
    CHECK(hotel::on_message(45, packet_with(ACCEPT_FRIEND_REQUESTS, ids_body({0, dave->id}))));
    fake::run_posted();
    CHECK(!g.are_friends(erin->id, dave->id) && g.has_request(dave->id, erin->id));

    // Declining some: the requests between them go, either way. Declining all: every request to Erin goes, not hers to others.
    std::vector<uint8_t> some = {0};
    for (uint8_t b : ids_body({alice->id})) some.push_back(b);
    CHECK(hotel::on_message(45, packet_with(DECLINE_FRIEND_REQUESTS, some)));
    fake::run_posted();
    CHECK(!g.has_request(erin->id, alice->id) && g.has_request(dave->id, erin->id));
    CHECK(g.request_friendship(erin->id, alice->id));
    CHECK(hotel::on_message(45, packet_with(DECLINE_FRIEND_REQUESTS, {1})));
    fake::run_posted();
    CHECK(std::ranges::empty(g.requests_to(erin->id)) && g.has_request(erin->id, alice->id));
    CHECK(fake::closed.empty());

    // A list shorter than its count is malformed: the connection closes.
    CHECK(g.request_friendship(dave->id, erin->id));
    CHECK(!hotel::on_message(45, packet_with(ACCEPT_FRIEND_REQUESTS, ids_body({dave->id}, 2))));

    // Limits: 200, 500 in Habbo Club, none with acc_infinite_friends.
    const int64_t now_s = fake::now_us / core::US_PER_S;
    CHECK(hotel::max_friends(*dave, now_s) == hotel::MAXIMUM_FRIENDS);
    dave->inventory.club.add(60, now_s);
    CHECK(hotel::max_friends(*dave, now_s) == hotel::MAXIMUM_FRIENDS_HC);
    dave->inventory.club.remove(-1, now_s);
    CHECK(hotel::max_friends(*dave, now_s) == hotel::MAXIMUM_FRIENDS);
    const hotel::Rank* rank = dave->rank;
    dave->rank = &hotel::RANKS[6];  // Administrator
    CHECK(hotel::max_friends(*dave, now_s) == std::numeric_limits<int32_t>::max());
    dave->rank = rank;

    g.remove_user(erin->id);
    g.remove_user(alice->id);
    g.remove_user(dave->id);
    end({45, 46});
}

// One room as NewNavigatorSearchResults lists it.
struct ListedRoom {
    int32_t id, owner_id, state, users, users_max, score, category;
    std::string name, owner_name, description;
    std::vector<std::string> tags;
};
ListedRoom read_listed_room(BodyReader& r) {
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
struct ResultList {
    std::string code, query;
    int32_t action;
    bool collapsed;
    int32_t mode;
    std::vector<ListedRoom> rooms;
};
// The lists of a NewNavigatorSearchResults for view and query.
std::vector<ResultList> read_search_results(const std::vector<uint8_t>& bytes, std::string_view view, std::string_view query) {
    BodyReader r{bytes};
    CHECK(r.str() == view && r.str() == query);
    std::vector<ResultList> lists;
    for (int32_t n = r.i32(); n > 0 && r.ok; n--) {
        ResultList l{};
        l.code = r.str();
        l.query = r.str();
        l.action = r.i32();
        l.collapsed = r.boolean();
        l.mode = r.i32();
        for (int32_t m = r.i32(); m > 0 && r.ok; m--) l.rooms.push_back(read_listed_room(r));
        lists.push_back(std::move(l));
    }
    CHECK(r.at_end());
    return lists;
}
std::vector<uint8_t> search_body(std::string_view view, std::string_view query) {
    std::vector<uint8_t> b;
    put_str(b, view);
    put_str(b, query);
    return b;
}
std::vector<uint8_t> i32_body(int32_t v) {
    std::vector<uint8_t> b;
    put_i32(b, v);
    return b;
}
std::vector<int32_t> ids_of(const ResultList& l) {
    std::vector<int32_t> ids;
    for (const ListedRoom& r : l.rooms) ids.push_back(r.id);
    return ids;
}

void rooms_and_navigator_search() {
    namespace in = hotel::packets::in;
    hotel::RoomStore& rooms = hotel::g_rooms;
    CHECK(rooms.all().empty());
    begin();
    CHECK(login(60, token_for("erin")));
    CHECK(login(61, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = hotel::g_users.find_by_username("erin");
    hotel::User* frank = hotel::g_users.find_by_username("frank");
    CHECK(erin && frank);
    if (!erin || !frank) return end({60, 61});
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(fd, packet_with(header, body)));
        fake::run_posted();
    };
    const auto search = [&](int fd, std::string_view view, std::string_view query) {
        send_from(fd, in::NAVIGATOR_SEARCH, search_body(view, query));
        CHECK(headers_sent_to(fd) == std::vector<uint16_t>{out::NEW_NAVIGATOR_SEARCH_RESULTS});
        return fake::sent.size() == 1 ? read_search_results(fake::sent[0].bytes, view, query) : std::vector<ResultList>{};
    };

    // The store: ids from 1, never reused.
    hotel::Room* a = rooms.create(erin->id, "Erin's place", "A cosy room", "model_a", 1, 25, 0);
    hotel::Room* b = rooms.create(frank->id, "Frank's Disco", "Dance!", "model_b", 2, 50, 2);
    CHECK(a && b && a->id == 1 && b->id == 2);
    if (!a || !b) return end({60, 61});
    b->tags = {"disco", "music"};
    hotel::Room* c = rooms.create(erin->id, "Secret", "", "model_c", 1, 10, 0);
    CHECK(c && c->id == 3);
    if (!c) return end({60, 61});
    c->state = hotel::RoomState::Invisible;
    CHECK(rooms.owned_by(erin->id) == 2 && rooms.owned_by(frank->id) == 1);
    CHECK(rooms.find(2) == b && &rooms.all()[1] == b && !rooms.find(4));

    // myworld_view: my rooms only, oldest first (all empty), the invisible one included; then favourites once there are any.
    std::vector<ResultList> lists = search(60, "myworld_view", "");
    CHECK(lists.size() == 1);
    if (lists.size() == 1) {
        CHECK(lists[0].code == "my" && lists[0].query.empty() && lists[0].action == 0 && !lists[0].collapsed && lists[0].mode == 0);
        CHECK(ids_of(lists[0]) == (std::vector<int32_t>{1, 3}));
        const ListedRoom& r = lists[0].rooms[0];
        CHECK(r.name == "Erin's place" && r.owner_id == erin->id && r.owner_name == "erin" && r.state == 0 && r.users == 0 &&
              r.users_max == 25 && r.description == "A cosy room" && r.score == 0 && r.category == 1 && r.tags.empty());
        CHECK(lists[0].rooms[1].state == 3);
    }
    erin->favorite_rooms = {2, 99};  // 99 does not exist
    erin->navigator_lists.push_back({"favorites", true, true});
    lists = search(60, "myworld_view", "");
    CHECK(lists.size() == 2);
    if (lists.size() == 2) {
        CHECK(lists[1].code == "favorites" && lists[1].mode == 1 && lists[1].collapsed && ids_of(lists[1]) == std::vector<int32_t>{2});
        CHECK(lists[1].rooms[0].owner_name == "frank" && lists[1].rooms[0].tags == (std::vector<std::string>{"disco", "music"}));
    }
    // A list by its code; official and room ads views have one empty list each.
    lists = search(60, "favorites", "");
    CHECK(lists.size() == 1 && lists[0].code == "favorites" && ids_of(lists[0]) == std::vector<int32_t>{2});
    lists = search(61, "my", "");
    CHECK(lists.size() == 1 && lists[0].code == "my" && ids_of(lists[0]) == std::vector<int32_t>{2});
    lists = search(61, "official_view", "");
    CHECK(lists.size() == 1 && lists[0].code == "official-root" && lists[0].mode == 1 && lists[0].rooms.empty());
    lists = search(61, "roomads_view", "");
    CHECK(lists.size() == 1 && lists[0].code == "categories" && lists[0].rooms.empty());
    send_from(61, in::NAVIGATOR_SEARCH, search_body("nonsense", ""));
    CHECK(fake::sent.empty());
    // hotel_view without Redis: popular alone (nobody is in a room, so it is empty), shown as thumbnails.
    lists = search(61, "hotel_view", "");
    CHECK(lists.size() == 1 && lists[0].code == "popular" && lists[0].mode == 1 && lists[0].rooms.empty());

    // Queries search every room but invisible ones into one "query" list: newest first among the found (all empty).
    const auto query_ids = [&](std::string_view q) {
        lists = search(61, "hotel_view", q);
        CHECK(lists.size() == 1 && lists[0].code == "query");
        return lists.size() == 1 ? ids_of(lists[0]) : std::vector<int32_t>{};
    };
    CHECK(query_ids("e") == (std::vector<int32_t>{1, 2}));  // names, owners, descriptions
    CHECK(query_ids("owner:FRANK") == std::vector<int32_t>{2});
    CHECK(query_ids("owner:fra").empty());               // owners match whole
    CHECK(query_ids("roomname:place") == std::vector<int32_t>{1});
    CHECK(query_ids("desc:cosy") == std::vector<int32_t>{1});
    CHECK(query_ids("tag:Disco") == std::vector<int32_t>{2});
    CHECK(query_ids("tag:dis").empty());                 // tags match whole
    CHECK(query_ids("anything:music") == std::vector<int32_t>{2});
    CHECK(query_ids("secret").empty());                  // invisible
    CHECK(query_ids("nonsense:dance") == std::vector<int32_t>{2});  // an unknown field searches anything
    send_from(61, in::NAVIGATOR_SEARCH, search_body("query", "disco"));  // "query" is the hotel view's search, and answered as it
    CHECK(fake::sent.size() == 1 && read_search_results(fake::sent[0].bytes, "hotel_view", "disco").size() == 1);

    // CanCreateRoom: 50 rooms each, 75 in Habbo Club.
    send_from(60, in::CAN_CREATE_ROOM, {});
    CHECK(headers_sent_to(60) == std::vector<uint16_t>{out::CAN_CREATE_ROOM});
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 0 && r.i32() == hotel::MAXIMUM_ROOMS_USER && r.at_end());
    }
    const int64_t now_s = fake::now_us / core::US_PER_S;
    erin->inventory.club.add(60, now_s);
    CHECK(hotel::max_rooms(*erin, now_s) == hotel::MAXIMUM_ROOMS_HC);
    erin->inventory.club.remove(-1, now_s);
    CHECK(hotel::max_rooms(*erin, now_s) == hotel::MAXIMUM_ROOMS_USER);
    // At the limit: 1, the limit.
    {
        std::vector<uint8_t> buf(64);
        hotel::Writer w(buf);
        CHECK((hotel::CanCreateRoomComposer{50, 50}.compose(w)));
        buf.resize(w.size());
        BodyReader r{buf};
        CHECK(r.i32() == 1 && r.i32() == 50 && r.at_end());
    }
    {
        std::vector<uint8_t> buf(64);
        hotel::Writer w(buf);
        CHECK(hotel::RoomCreatedComposer{*a}.compose(w));
        buf.resize(w.size());
        BodyReader r{buf};
        CHECK(r.i32() == 1 && r.str() == "Erin's place" && r.at_end());
    }
    // Without Redis, a new room is not created.
    {
        std::vector<uint8_t> body;
        put_str(body, "New room");
        put_str(body, "");
        put_str(body, "model_a");
        put_i32(body, 1);
        put_i32(body, 25);
        put_i32(body, 0);
        send_from(60, in::CREATE_ROOM, body);
        CHECK(fake::sent.empty() && rooms.all().size() == 3);
        body.resize(body.size() - 4);  // short: malformed
        CHECK(!hotel::on_message(60, packet_with(in::CREATE_ROOM, body)));
    }

    // DeleteRoom: only the owner's own, never their home room.
    send_from(61, in::DELETE_ROOM, i32_body(1));  // erin's
    CHECK(rooms.find(1));
    erin->home_room = 1;
    send_from(60, in::DELETE_ROOM, i32_body(1));
    CHECK(rooms.find(1));
    erin->home_room = 0;
    send_from(60, in::DELETE_ROOM, i32_body(1));
    CHECK(!rooms.find(1) && rooms.all().size() == 2);
    send_from(60, in::DELETE_ROOM, i32_body(42));  // none such: ignored
    hotel::Room* d = rooms.create(erin->id, "Again", "", "model_a", 1, 25, 0);
    CHECK(d && d->id == 4);  // ids are not reused

    // The store's limit.
    while (rooms.all().size() < core::MAX_ROOMS) CHECK(rooms.create(frank->id, "Filler", "", "model_a", 1, 25, 0) != nullptr);
    CHECK(!rooms.create(frank->id, "One too many", "", "model_a", 1, 25, 0));

    while (!rooms.all().empty()) rooms.remove(rooms.all().front().id);
    erin->favorite_rooms.clear();
    erin->navigator_lists.clear();
    end({60, 61});
}

// The first packet with this header sent to conn, or nullptr.
const fake::Sent* sent_with(int conn, uint16_t header) {
    for (const fake::Sent& s : fake::sent)
        if (s.conn == conn && header_of(s) == header) return &s;
    return nullptr;
}

void room_models() {
    // 3 by 3, the door at (1, 0) facing 2 on an '0'; a short row, an odd character, upper case.
    auto m = hotel::RoomModel::parse("t", "1|0|2|1|x0x\r\n0Ab\r\n0\x01");
    CHECK(m != nullptr);
    if (!m) return;
    CHECK(m->name() == "t" && m->door_x() == 1 && m->door_y() == 0 && m->door_direction() == 2 && m->club_only());
    CHECK(m->width() == 3 && m->height() == 3 && m->heightmap() == "x0x\r0Ab\r0\x01");
    CHECK(m->tile_height(0, 0) == -1 && m->tile_height(1, 0) == 0 && m->tile_height(1, 1) == 10 && m->tile_height(2, 1) == 11);
    CHECK(m->tile_height(0, 2) == -1);  // a row shorter than the first: no tiles, as Arcturus
    CHECK(m->tile_height(3, 0) == -1 && m->tile_height(0, 3) == -1 && m->tile_height(-1, 0) == -1);
    CHECK(m->door_z() == 0);
    auto odd = hotel::RoomModel::parse("o", "0|0|4|0|00\r\n0\x01");  // a door on '0'; \x01 in a row of the right length is 9
    CHECK(odd && odd->tile_height(1, 1) == 9);
    // A door drawn as 'x' stands at the height of the tile in front.
    auto xdoor = hotel::RoomModel::parse("x", "0|1|2|0|xxx\r\nx34\r\n");
    CHECK(xdoor && xdoor->door_z() == 3 && xdoor->height() == 2);
    CHECK(!hotel::RoomModel::parse("bad", "1|0|2|0"));
    CHECK(!hotel::RoomModel::parse("bad", "a|0|2|0|00"));
    CHECK(!hotel::RoomModel::parse("bad", "1|0|9|0|00"));
    CHECK(!hotel::RoomModel::parse("bad", "1|0|2|2|00"));
    CHECK(!hotel::RoomModel::parse("bad", "1|0|2|0|\r\n"));

    // Cached while held, shared by name; gone when the last holder lets go.
    hotel::cache_room_model(m);
    CHECK(hotel::cached_room_model("t") == m && !hotel::cached_room_model("o"));
    m.reset();
    CHECK(!hotel::cached_room_model("t"));
}

void entering_rooms() {
    namespace in = hotel::packets::in;
    hotel::RoomStore& rooms = hotel::g_rooms;
    begin();
    CHECK(login(70, token_for("erin")));
    CHECK(login(71, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = hotel::g_users.find_by_username("erin");
    hotel::User* frank = hotel::g_users.find_by_username("frank");
    CHECK(erin && frank);
    if (!erin || !frank) return end({70, 71});
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(fd, packet_with(header, body)));
        fake::run_posted();
    };
    const auto enter_body = [](int32_t id, std::string_view password) {
        std::vector<uint8_t> b;
        put_i32(b, id);
        put_str(b, password);
        return b;
    };
    // No Redis here: the model is cached by the test, so no room has to fetch it.
    auto model = hotel::RoomModel::parse("test_model", "1|0|2|0|x0x\r\n000\r\n001");
    CHECK(model != nullptr);
    if (!model) return end({70, 71});
    hotel::cache_room_model(model);
    hotel::Room* room = rooms.create(erin->id, "Erin's", "", "test_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({70, 71});
    const int32_t id = room->id;

    // GetGuestRoom: RoomData, entering unless the flags are 0 and 1.
    {
        std::vector<uint8_t> b = i32_body(id);
        put_i32(b, 1);
        put_i32(b, 0);
        send_from(71, in::GET_GUEST_ROOM, b);
        CHECK(headers_sent_to(71) == std::vector<uint16_t>{out::ROOM_DATA});
        if (const fake::Sent* s = sent_with(71, out::ROOM_DATA)) {
            BodyReader r{s->bytes};
            CHECK(r.boolean() && r.i32() == id && r.str() == "Erin's" && r.i32() == erin->id && r.str() == "erin");
        }
        b = i32_body(id);
        put_i32(b, 0);
        put_i32(b, 1);
        send_from(71, in::GET_GUEST_ROOM, b);
        if (const fake::Sent* s = sent_with(71, out::ROOM_DATA)) CHECK(!BodyReader{s->bytes}.boolean());
        send_from(71, in::GET_GUEST_ROOM, [] { auto b = i32_body(999); put_i32(b, 0); put_i32(b, 0); return b; }());
        CHECK(fake::sent.empty());
    }

    // Step one, for someone else's open room.
    send_from(71, in::ROOM_ENTER, enter_body(id, ""));
    CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::HIDE_DOORBELL, out::ROOM_OPEN, out::ROOM_READY, out::ROOM_PAINT,
                                                       out::ROOM_RIGHTS, out::ROOM_SCORE, out::ROOM_EVENT}));
    if (const fake::Sent* s = sent_with(71, out::ROOM_READY)) {
        BodyReader r{s->bytes};
        CHECK(r.str() == "test_model" && r.i32() == id && r.at_end());
    }
    if (const fake::Sent* s = sent_with(71, out::ROOM_PAINT)) {
        BodyReader r{s->bytes};
        CHECK(r.str() == "landscape" && r.str() == "0.0" && r.at_end());
    }
    if (const fake::Sent* s = sent_with(71, out::ROOM_RIGHTS)) CHECK(BodyReader{s->bytes}.i32() == 0);
    if (const fake::Sent* s = sent_with(71, out::ROOM_SCORE)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 0 && r.boolean() && r.at_end());  // may vote: not the owner
    }
    CHECK(frank->loading_room == id && !frank->room && room->model_data == model);
    send_from(71, in::ROOM_ENTER, enter_body(id, ""));  // while loading: ignored
    CHECK(fake::sent.empty());

    // Step two: the maps, then the room.
    send_from(71, in::FURNITURE_ALIASES, {});
    CHECK(headers_sent_to(71) ==
          (std::vector<uint16_t>{out::ROOM_RELATIVE_MAP, out::ROOM_HEIGHT_MAP, out::ROOM_RIGHTS, out::ROOM_USERS, out::ROOM_USER_STATUS,
                                 out::ROOM_USERS, out::ROOM_USER_STATUS, out::ROOM_USER_EFFECT, out::ROOM_USERS, out::ROOM_PANE,
                                 out::ROOM_THICKNESS, out::ROOM_DATA, out::ROOM_WALL_ITEMS, out::ROOM_FLOOR_ITEMS,
                                 out::ROOM_USERS_GUILD_BADGES}));
    if (const fake::Sent* s = sent_with(71, out::ROOM_RELATIVE_MAP)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 3 && r.i32() == 9);
        std::vector<int16_t> tiles;
        for (int i = 0; i < 9; i++) tiles.push_back(r.i16());
        // No tile is 32767, the door 64 * 256, a tile its height * 256.
        CHECK(tiles == (std::vector<int16_t>{32767, 16384, 32767, 0, 0, 0, 0, 0, 256}) && r.at_end());
    }
    if (const fake::Sent* s = sent_with(71, out::ROOM_HEIGHT_MAP)) {
        BodyReader r{s->bytes};
        CHECK(r.boolean() && r.i32() == -1 && r.str() == "x0x\r000\r001" && r.at_end());
    }
    if (const fake::Sent* s = sent_with(71, out::ROOM_USERS)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.i32() == frank->id && r.str() == "frank" && r.str() == frank->motto() && r.str() == frank->look());
        CHECK(r.i32() == 0 && r.i32() == 1 && r.i32() == 0 && r.str() == "0.0" && r.i32() == 2 && r.i32() == 1);  // unit 0 at the door
        CHECK(r.str() == frank->gender() && r.i32() == -1 && r.i32() == -1 && r.str().empty() && r.str().empty());
        CHECK(r.i32() == frank->achievement_score && r.boolean() && r.at_end());
    }
    if (const fake::Sent* s = sent_with(71, out::ROOM_USER_STATUS)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.i32() == 0 && r.i32() == 1 && r.i32() == 0 && r.str() == "0.0" && r.i32() == 2 && r.i32() == 2);
        CHECK(r.str() == "/flatctrl 0/" && r.at_end());
    }
    CHECK(frank->room == room && frank->loading_room == 0 && frank->in_room() && room->user_count() == 1);
    send_from(71, in::ROOM_ENTRY_DATA, {});  // entered already: nothing more
    CHECK(fake::sent.empty());

    // The owner comes in: owner and moderator rights for them; frank sees them arrive.
    send_from(70, in::ROOM_ENTER, enter_body(id, ""));
    CHECK(headers_sent_to(70) == (std::vector<uint16_t>{out::HIDE_DOORBELL, out::ROOM_OPEN, out::ROOM_READY, out::ROOM_PAINT,
                                                       out::ROOM_OWNER, out::ROOM_RIGHTS, out::ROOM_RIGHTS_LIST, out::ROOM_SCORE,
                                                       out::ROOM_EVENT}));
    if (const fake::Sent* s = sent_with(70, out::ROOM_RIGHTS)) CHECK(BodyReader{s->bytes}.i32() == 5);
    if (const fake::Sent* s = sent_with(70, out::ROOM_SCORE)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 0 && !r.boolean());  // the owner may not vote
    }
    send_from(70, in::ROOM_ENTRY_DATA, {});
    CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::ROOM_USERS, out::ROOM_USER_STATUS, out::ROOM_USER_EFFECT}));
    if (const fake::Sent* s = sent_with(71, out::ROOM_USERS)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.i32() == erin->id && r.str() == "erin");
    }
    // erin's full list: both, in the order they came.
    {
        int users = 0;
        for (const fake::Sent& s : fake::sent)
            if (s.conn == 70 && header_of(s) == out::ROOM_USERS && ++users == 2) {
                BodyReader r{s.bytes};
                CHECK(r.i32() == 2 && r.i32() == frank->id);
            }
    }
    if (const fake::Sent* s = sent_with(70, out::ROOM_USER_STATUS)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.i32() == 1);  // erin's unit is 1
        CHECK(r.i32() == 1 && r.i32() == 0 && r.str() == "0.0" && r.i32() == 2 && r.i32() == 2);
        CHECK(r.str() == "/flatctrl 5/" && r.at_end());
    }
    if (const fake::Sent* s = sent_with(70, out::ROOM_PANE)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == id && r.boolean() && r.at_end());
    }
    // The navigator counts them.
    CHECK(room->user_count() == 2);

    // Back to the hotel view: HotelView, and the others see the unit go.
    send_from(71, in::HOTEL_VIEW, {});
    CHECK(headers_sent_to(71) == std::vector<uint16_t>{out::HOTEL_VIEW});
    CHECK(headers_sent_to(70) == std::vector<uint16_t>{out::ROOM_USER_REMOVE});
    if (const fake::Sent* s = sent_with(70, out::ROOM_USER_REMOVE)) CHECK(BodyReader{s->bytes}.str() == "0");
    CHECK(!frank->room && !frank->in_room() && room->user_count() == 1);

    // Locked: closed to all but the owner (no doorbell yet). Password: any case; the wrong one is an error.
    room->state = hotel::RoomState::Locked;
    send_from(71, in::ROOM_ENTER, enter_body(id, ""));
    CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::ROOM_ACCESS_DENIED, out::HOTEL_VIEW}));
    room->state = hotel::RoomState::Password;
    room->password = "Secret";
    send_from(71, in::ROOM_ENTER, enter_body(id, "nope"));
    CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::GENERIC_ERROR, out::HOTEL_VIEW}));
    if (const fake::Sent* s = sent_with(71, out::GENERIC_ERROR)) CHECK(BodyReader{s->bytes}.i32() == -100002);
    send_from(71, in::ROOM_ENTER, enter_body(id, "sECRET"));
    CHECK(headers_sent_to(71).size() == 7 && frank->loading_room == id);
    send_from(71, in::HOTEL_VIEW, {});  // gives up while loading
    CHECK(frank->loading_room == 0 && !frank->room);
    room->state = hotel::RoomState::Invisible;
    send_from(71, in::ROOM_ENTER, enter_body(id, ""));
    CHECK(headers_sent_to(71) == std::vector<uint16_t>{out::HOTEL_VIEW});
    // Full: an error after HideDoorbell.
    room->state = hotel::RoomState::Open;
    room->users_max = 1;
    send_from(71, in::ROOM_ENTER, enter_body(id, ""));
    CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::HIDE_DOORBELL, out::ROOM_ENTER_ERROR}));
    if (const fake::Sent* s = sent_with(71, out::ROOM_ENTER_ERROR)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.str().empty() && r.at_end());
    }
    CHECK(frank->loading_room == 0);
    room->users_max = 25;
    send_from(71, in::ROOM_ENTER, enter_body(999, ""));  // no such room
    CHECK(fake::sent.empty());

    // A model Redis has to give: none here, so back to the hotel view.
    hotel::Room* other = rooms.create(frank->id, "Frank's", "", "not_cached", 1, 25, 0);
    CHECK(other != nullptr);
    if (other) {
        send_from(71, in::ROOM_ENTER, enter_body(other->id, ""));
        CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::HIDE_DOORBELL, out::HOTEL_VIEW}));
        CHECK(frank->loading_room == 0 && !other->model_data);
    }

    // Entering another room leaves the first.
    send_from(71, in::ROOM_ENTER, enter_body(id, ""));
    send_from(71, in::ROOM_ENTRY_DATA, {});
    CHECK(frank->room == room && room->user_count() == 2);
    hotel::Room* third = rooms.create(frank->id, "Third", "", "test_model", 1, 25, 0);
    CHECK(third != nullptr);
    if (third) {
        send_from(71, in::ROOM_ENTER, enter_body(third->id, ""));
        CHECK(headers_sent_to(70) == std::vector<uint16_t>{out::ROOM_USER_REMOVE} && room->user_count() == 1);
        send_from(71, in::ROOM_ENTRY_DATA, {});
        CHECK(frank->room == third && third->model_data == room->model_data);  // one model, shared
    }

    // Going offline leaves the room.
    hotel::on_closed(71);
    fake::run_posted();
    CHECK(!frank->room && !frank->in_room() && (!third || third->user_count() == 0));
    CHECK(!third || !third->model_data);  // nobody in it: let go of its model

    // Deleting a room puts everyone in it back at the hotel view.
    send_from(70, in::DELETE_ROOM, i32_body(id));
    CHECK(headers_sent_to(70) == std::vector<uint16_t>{out::HOTEL_VIEW});
    CHECK(!erin->room && !rooms.find(id));

    while (!rooms.all().empty()) rooms.remove(rooms.all().front().id);
    erin->visited_rooms.clear();
    frank->visited_rooms.clear();
    end({70});
}

void walking() {
    namespace in = hotel::packets::in;
    hotel::RoomStore& rooms = hotel::g_rooms;
    // The door at (0, 0); a wall across row 1; a slope at (2, 3) and (2, 4).
    auto model = hotel::RoomModel::parse("walk_model", "0|0|2|0|00000\r\n0xxx0\r\n00000\r\n00100\r\n00200");
    CHECK(model != nullptr);
    if (!model) return;
    hotel::cache_room_model(model);
    hotel::Room* room = rooms.create(1, "Walk", "", "walk_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return;
    room->model_data = model;
    const auto at = [](int32_t x, int32_t y) { return uint16_t(y * 5 + x); };
    hotel::RoomUnit a;
    a.x = 0;
    a.y = 0;
    room->units.push_back(a);
    const auto path = [&](int32_t fx, int32_t fy, int32_t x, int32_t y) {
        room->units[0].x = fx;
        room->units[0].y = fy;
        return hotel::find_path(*room, room->units[0], x, y);
    };
    // Straight along the top: the next step is last.
    CHECK(path(0, 0, 4, 0) == (std::vector<uint16_t>{at(4, 0), at(3, 0), at(2, 0), at(1, 0)}));
    CHECK(path(0, 0, 4, 2).size() == 5);  // around the wall
    CHECK(path(0, 0, 0, 0).empty() && path(0, 0, 2, 1).empty() && path(0, 0, 7, 7).empty());
    // A step climbs 1 at most, and falls any height: (1, 4) to (2, 4) goes up the slope at (2, 3).
    CHECK(path(1, 4, 2, 4) == (std::vector<uint16_t>{at(2, 4), at(2, 3)}));
    CHECK(path(2, 4, 1, 4) == std::vector<uint16_t>{at(1, 4)});
    // Other units: avoided away from the door; when that leaves no way, walked through; never stood on.
    hotel::RoomUnit b;
    b.x = 3;
    b.y = 0;
    room->units.push_back(b);
    std::vector<uint16_t> p = path(2, 0, 4, 0);
    CHECK(!p.empty() && std::ranges::find(p, at(3, 0)) == p.end());
    room->units[1].x = 4;
    room->units[1].y = 2;
    CHECK(path(4, 0, 4, 2).empty());  // the goal is taken
    room->units[1].x = 4;
    room->units[1].y = 1;
    p = path(4, 0, 4, 2);  // the long way round, past the door, rather than through them
    CHECK(p.size() == 8 && std::ranges::find(p, at(4, 1)) == p.end());
    room->units.clear();
    room->model_data.reset();
    // A diagonal needs one of the two tiles beside it.
    {
        auto corner = hotel::RoomModel::parse("corner", "0|0|2|0|0x\r\nx0");
        auto open = hotel::RoomModel::parse("open", "0|0|2|0|00\r\nx0");
        CHECK(corner && open);
        if (corner && open) {
            hotel::Room r;
            hotel::RoomUnit u;
            r.model_data = corner;
            r.units.push_back(u);
            CHECK(hotel::find_path(r, r.units[0], 1, 1).empty());
            r.model_data = open;
            CHECK(hotel::find_path(r, r.units[0], 1, 1) == std::vector<uint16_t>{3});
        }
        // A corridor with someone in it, 3 from the door: the only way is through them.
        auto corridor = hotel::RoomModel::parse("corridor", "0|0|2|0|000000");
        CHECK(corridor != nullptr);
        if (corridor) {
            hotel::Room r;
            r.model_data = corridor;
            hotel::RoomUnit u, other;
            u.x = 2;
            other.x = 3;
            r.units = {u, other};
            CHECK(hotel::find_path(r, r.units[0], 5, 0) == (std::vector<uint16_t>{5, 4, 3}));
            CHECK(hotel::find_path(r, r.units[0], 3, 0).empty());  // but not onto them
        }
    }

    // In a room: one step a tick, everyone told, from the tile being left.
    begin();
    CHECK(login(80, token_for("erin")));
    CHECK(login(81, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = hotel::g_users.find_by_username("erin");
    hotel::User* frank = hotel::g_users.find_by_username("frank");
    CHECK(erin && frank);
    if (!erin || !frank) return end({80, 81});
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(fd, packet_with(header, body)));
        fake::run_posted();
    };
    const auto walk_to = [&](int fd, int32_t x, int32_t y) {
        std::vector<uint8_t> b = i32_body(x);
        put_i32(b, y);
        send_from(fd, in::WALK, b);
    };
    const auto tick = [] {
        fake::sent.clear();
        hotel::cycle_rooms();
        fake::run_posted();
    };
    struct Status {
        int32_t unit, x, y;
        std::string z;
        int32_t head, body;
        std::string status;
    };
    const auto statuses = [](int fd) {
        std::vector<Status> out;
        if (const fake::Sent* s = sent_with(fd, out::ROOM_USER_STATUS)) {
            BodyReader r{s->bytes};
            for (int32_t n = r.i32(); n > 0 && r.ok; n--) {
                Status st;
                st.unit = r.i32();
                st.x = r.i32();
                st.y = r.i32();
                st.z = r.str();
                st.head = r.i32();
                st.body = r.i32();
                st.status = r.str();
                out.push_back(st);
            }
            CHECK(r.at_end());
        }
        return out;
    };
    std::vector<uint8_t> enter = i32_body(room->id);
    put_str(enter, "");
    for (int fd : {80, 81}) {
        send_from(fd, in::ROOM_ENTER, enter);
        send_from(fd, in::ROOM_ENTRY_DATA, {});
    }
    CHECK(erin->room == room && frank->room == room);
    tick();
    CHECK(fake::sent.empty());  // nobody walking: nothing to tell
    // frank, unit 1, walks two tiles east of the door, 4 to the ground below.
    walk_to(81, 0, 2);
    CHECK(fake::sent.empty());
    tick();
    std::vector<Status> st = statuses(80);
    CHECK(st.size() == 1 && headers_sent_to(81) == std::vector<uint16_t>{out::ROOM_USER_STATUS});
    if (st.size() == 1) {
        CHECK(st[0].unit == 1 && st[0].x == 0 && st[0].y == 0 && st[0].z == "0.0" && st[0].head == 4 && st[0].body == 4);
        CHECK(st[0].status == "/flatctrl 0/mv 0,1,0.0/");
    }
    tick();
    st = statuses(80);
    CHECK(st.size() == 1 && st[0].x == 0 && st[0].y == 1 && st[0].status == "/flatctrl 0/mv 0,2,0.0/");
    tick();  // arrived: the status without "mv"
    st = statuses(80);
    CHECK(st.size() == 1 && st[0].x == 0 && st[0].y == 2 && st[0].status == "/flatctrl 0/");
    tick();
    CHECK(fake::sent.empty());
    // Up the slope: z goes with the tile.
    // Up the slope, by (1, 2) and (2, 3): (1, 3) to (2, 4) would climb 2. z goes with the tile.
    walk_to(81, 2, 4);
    for (int i = 0; i < 3; i++) tick();
    st = statuses(80);
    CHECK(st.size() == 1 && st[0].x == 2 && st[0].y == 3 && st[0].z == "1.0" && st[0].status == "/flatctrl 0/mv 2,4,2.0/");
    tick();
    // Walks to where they stand, to no tile, or out of the map: ignored.
    walk_to(81, 2, 4);
    walk_to(81, 2, 1);
    walk_to(81, 9, 9);
    tick();
    tick();
    CHECK(fake::sent.empty());
    // Malformed: closed.
    CHECK(!hotel::on_message(81, packet_with(in::WALK, i32_body(1))));

    // Onto the door: out of the room on the next tick, to the hotel view; erin sees them go.
    walk_to(80, 1, 0);
    tick();
    walk_to(80, 0, 0);
    tick();
    CHECK(statuses(81).size() == 1 && erin->room == room);
    tick();
    CHECK(headers_sent_to(80) == std::vector<uint16_t>{out::HOTEL_VIEW});
    CHECK(headers_sent_to(81) == std::vector<uint16_t>{out::ROOM_USER_REMOVE});
    CHECK(!erin->room && room->user_count() == 1);

    hotel::leave_room(*frank, false);
    while (!rooms.all().empty()) rooms.remove(rooms.all().front().id);
    erin->visited_rooms.clear();
    frank->visited_rooms.clear();
    end({80, 81});
}

void room_actions() {
    namespace in = hotel::packets::in;
    hotel::RoomStore& rooms = hotel::g_rooms;
    auto model = hotel::RoomModel::parse("chat_model", "0|0|2|0|00000\r\n00000\r\n00000");
    CHECK(model != nullptr);
    if (!model) return;
    hotel::cache_room_model(model);
    begin();
    CHECK(login(82, token_for("erin")));
    CHECK(login(83, token_for("frank")));
    fake::run_posted();
    hotel::User* gina = hotel::g_users.find_by_username("erin");
    hotel::User* hank = hotel::g_users.find_by_username("frank");
    CHECK(gina && hank);
    if (!gina || !hank) return end({82, 83});
    hotel::Room* room = rooms.create(gina->id, "Chat", "", "chat_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({82, 83});
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(fd, packet_with(header, body)));
        fake::run_posted();
    };
    const auto tick = [] {
        fake::sent.clear();
        hotel::cycle_rooms();
        fake::run_posted();
    };
    std::vector<uint8_t> enter = i32_body(room->id);
    put_str(enter, "");
    for (int fd : {82, 83}) {
        send_from(fd, in::ROOM_ENTER, enter);
        send_from(fd, in::ROOM_ENTRY_DATA, {});
    }
    CHECK(gina->room == room && hank->room == room);
    hotel::RoomUnit* g = room->unit_of(*gina);  // unit 0, the owner
    hotel::RoomUnit* h = room->unit_of(*hank);  // unit 1
    if (!g || !h) return end({82, 83});
    const auto chat_body = [](std::string_view text, std::optional<int32_t> bubble) {
        std::vector<uint8_t> b;
        put_str(b, text);
        if (bubble) put_i32(b, *bubble);
        return b;
    };
    struct Chat {
        int32_t unit = -1;
        std::string text;
        int32_t emotion = -1, bubble = -1, links = -1, length = -1;
    };
    const auto chat_to = [](int fd, uint16_t header) {
        Chat c;
        if (const fake::Sent* s = sent_with(fd, header)) {
            BodyReader r{s->bytes};
            c.unit = r.i32();
            c.text = r.str();
            c.emotion = r.i32();
            c.bubble = r.i32();
            c.links = r.i32();
            c.length = r.i32();
            CHECK(r.at_end());
        }
        return c;
    };
    const auto status_text = [](int fd) {
        std::string out;
        if (const fake::Sent* s = sent_with(fd, out::ROOM_USER_STATUS)) {
            BodyReader r{s->bytes};
            for (int32_t n = r.i32(); n > 0 && r.ok; n--) {
                const int32_t unit = r.i32();
                r.i32(), r.i32(), r.str();
                const int32_t head = r.i32();
                const int32_t body = r.i32();
                const std::string status = r.str();
                out += std::to_string(unit) + " " + std::to_string(head) + "," + std::to_string(body) + " " + status + ";";
            }
        }
        return out;
    };

    // Talk: not idle, not typing, then the message, with its face, bubble and length.
    send_from(83, in::TALK, chat_body("hi :)", 3));
    const std::vector<uint16_t> talked{out::ROOM_UNIT_IDLE, out::ROOM_USER_TYPING, out::ROOM_USER_TALK};
    CHECK(headers_sent_to(82) == talked && headers_sent_to(83) == talked);
    Chat c = chat_to(82, out::ROOM_USER_TALK);
    CHECK(c.unit == 1 && c.text == "hi :)" && c.emotion == 1 && c.bubble == 3 && c.links == 0 && c.length == 5);
    // Colours only for club members; trailing whitespace off; faces found before; bad and staff bubbles are the normal one.
    send_from(83, in::TALK, chat_body("@red@wow :O   ", std::nullopt));
    c = chat_to(82, out::ROOM_USER_TALK);
    CHECK(c.text == "wow :O" && c.emotion == 3 && c.bubble == 0 && c.length == 6);
    send_from(83, in::TALK, chat_body("   ", 37));
    c = chat_to(82, out::ROOM_USER_TALK);
    CHECK(c.text == " " && c.bubble == 0);
    send_from(83, in::TALK, chat_body("x", 46));
    CHECK(chat_to(82, out::ROOM_USER_TALK).bubble == 0);
    // Empty: only the typing stops. Too long: nothing at all.
    send_from(83, in::TALK, chat_body("", 0));
    CHECK(headers_sent_to(82) == (std::vector<uint16_t>{out::ROOM_UNIT_IDLE, out::ROOM_USER_TYPING}));
    send_from(83, in::TALK, chat_body(std::string(101, 'a'), 0));
    CHECK(fake::sent.empty());
    hank->chat_counter = 0;
    // Distance: talk is heard within the room's chat distance, by the owner from anywhere; a shout everywhere.
    room->chat_distance = 2;
    h->x = 4;
    h->y = 2;
    send_from(82, in::TALK, chat_body("far", 0));
    CHECK(!sent_with(83, out::ROOM_USER_TALK) && sent_with(82, out::ROOM_USER_TALK));
    send_from(83, in::TALK, chat_body("far", 0));
    CHECK(sent_with(82, out::ROOM_USER_TALK));
    send_from(82, in::SHOUT, chat_body("FAR", 0));
    CHECK(chat_to(83, out::ROOM_USER_SHOUT).text == "FAR");
    h->x = 2;
    h->y = 0;
    send_from(82, in::TALK, chat_body("near", 0));
    CHECK(chat_to(83, out::ROOM_USER_TALK).text == "near");
    room->chat_distance = 50;
    gina->chat_counter = hank->chat_counter = 0;
    // Whisper: to its target and back to its sender; to nobody, or without a message, not at all.
    send_from(83, in::WHISPER, chat_body("ERIN psst :(", 0));
    c = chat_to(82, out::ROOM_USER_WHISPER);
    CHECK(c.unit == 1 && c.text == "psst :(" && c.emotion == 4 && chat_to(83, out::ROOM_USER_WHISPER).text == "psst :(");
    send_from(83, in::WHISPER, chat_body("nobody psst", 0));
    CHECK(fake::sent.empty());
    send_from(83, in::WHISPER, chat_body("erin", 0));
    CHECK(fake::sent.empty());
    // Flood: the sixth message in a row mutes for 30 s and 30 more for each time squared; muted, nothing is said.
    hank->chat_counter = 0;
    for (int i = 0; i < 5; i++) send_from(83, in::TALK, chat_body("spam", 0));
    CHECK(sent_with(82, out::ROOM_USER_TALK));
    send_from(83, in::TALK, chat_body("spam", 0));
    CHECK(!sent_with(82, out::ROOM_USER_TALK));
    const fake::Sent* flood = sent_with(83, out::FLOOD_COUNTER);
    const fake::Sent* muted = sent_with(83, out::MUTED_WHISPER);
    CHECK(flood && muted && hank->chat_counter == 0);
    if (flood) CHECK(BodyReader{flood->bytes}.i32() == 60);
    send_from(83, in::TALK, chat_body("let me", 0));
    CHECK(fake::sent.empty());
    hank->mute_end_s = 0;
    hank->muted_count = 0;
    // The owner is never flood muted; the count goes down one a second, every other tick.
    for (int i = 0; i < 7; i++) send_from(82, in::TALK, chat_body("mine", 0));
    CHECK(sent_with(83, out::ROOM_USER_TALK) && gina->chat_counter == 7);
    tick();
    tick();
    CHECK(gina->chat_counter == 6);
    gina->chat_counter = 0;
    // A rank with a prefix: the name changes around the message.
    const hotel::Rank* member = hank->rank;
    hank->rank = hotel::find_rank(7);
    send_from(83, in::SHOUT, chat_body("hear ye", 0));
    CHECK(headers_sent_to(82) == (std::vector<uint16_t>{out::ROOM_UNIT_IDLE, out::ROOM_USER_TYPING, out::ROOM_USER_NAME_CHANGED,
                                                        out::ROOM_USER_SHOUT, out::ROOM_USER_NAME_CHANGED}));
    if (const fake::Sent* s = sent_with(82, out::ROOM_USER_NAME_CHANGED)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == hank->id && r.i32() == 1 && r.str() == "[<font color=\"#A1A1A1\">ADM</font>] frank" && r.at_end());
    }
    hank->rank = member;

    // Typing, dancing, waving: to everyone.
    send_from(83, in::START_TYPING, {});
    CHECK(headers_sent_to(82) == std::vector<uint16_t>{out::ROOM_USER_TYPING});
    send_from(83, in::DANCE, i32_body(2));
    CHECK(headers_sent_to(82) == (std::vector<uint16_t>{out::ROOM_UNIT_IDLE, out::ROOM_USER_DANCE}) && h->dance == 2);
    send_from(83, in::DANCE, i32_body(9));
    CHECK(fake::sent.empty());
    send_from(83, in::ACTION, i32_body(1));
    CHECK(headers_sent_to(82) == (std::vector<uint16_t>{out::ROOM_UNIT_IDLE, out::ROOM_USER_ACTION}));
    // The idle action: the dance stops, idle; an unknown action is none.
    send_from(83, in::ACTION, i32_body(5));
    CHECK(headers_sent_to(82) == (std::vector<uint16_t>{out::ROOM_USER_DANCE, out::ROOM_UNIT_IDLE, out::ROOM_USER_ACTION}));
    CHECK(hotel::is_idle(*h) && h->dance == 0);
    send_from(83, in::ACTION, i32_body(42));
    if (const fake::Sent* s = sent_with(82, out::ROOM_USER_ACTION)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.i32() == 0);
    }
    // A sign: shown on the next tick, once.
    send_from(83, in::SIGN, i32_body(7));
    tick();
    CHECK(status_text(82) == "1 2,2 /flatctrl 0/sign 7/;");
    tick();
    CHECK(fake::sent.empty());
    // Sitting: at once, on a straight rotation; looking turns only the head then; walking stands up.
    h->body_rotation = h->head_rotation = 3;
    send_from(83, in::SIT, {});
    CHECK(status_text(82) == "1 3,2 /flatctrl 0/sit 0.5/;");
    std::vector<uint8_t> look = i32_body(1);
    put_i32(look, 1);
    send_from(83, in::LOOK_AT, look);
    CHECK(fake::sent.empty());
    tick();
    CHECK(status_text(82) == "1 3,2 /flatctrl 0/sit 0.5/;");  // 3 is more than one from the body's 2
    std::vector<uint8_t> walk = i32_body(2);
    put_i32(walk, 1);
    send_from(83, in::WALK, walk);
    tick();
    CHECK(status_text(82) == "1 4,4 /flatctrl 0/mv 2,1,0.0/;" && !h->sitting);
    tick();
    look = i32_body(0);
    put_i32(look, 1);
    send_from(83, in::LOOK_AT, look);
    tick();
    CHECK(status_text(82) == "1 6,6 /flatctrl 0/;");
    // Idle after 300 ticks; out after 900, unless the owner.
    g->idle_ticks = h->idle_ticks = hotel::IDLE_TICKS;
    tick();
    CHECK(headers_sent_to(82) == (std::vector<uint16_t>{out::ROOM_UNIT_IDLE, out::ROOM_UNIT_IDLE}));
    g->idle_ticks = h->idle_ticks = hotel::IDLE_KICK_TICKS - 1;
    tick();
    CHECK(hank->room == nullptr && gina->room == room && headers_sent_to(83) == std::vector<uint16_t>{out::HOTEL_VIEW});
    CHECK(headers_sent_to(82) == std::vector<uint16_t>{out::ROOM_USER_REMOVE});

    hotel::leave_room(*gina, false);
    while (!rooms.all().empty()) rooms.remove(rooms.all().front().id);
    gina->chat_counter = hank->chat_counter = 0;
    end({82, 83});
}

int main() {
    hotel::start();
    struct Test {
        const char* name;
        void (*fn)();
    };
    const Test tests[] = {
        {"login_sends_the_login_packets", login_sends_the_login_packets},
        {"bad_ticket_closes", bad_ticket_closes},
        {"malformed_messages_close", malformed_messages_close},
        {"unknown_packets_are_ignored", unknown_packets_are_ignored},
        {"silent_connection_times_out", silent_connection_times_out},
        {"logged_in_connection_does_not_time_out", logged_in_connection_does_not_time_out},
        {"second_login_replaces_the_first", second_login_replaces_the_first},
        {"ended_session_disconnects", ended_session_disconnects},
        {"packets_for_a_closed_connection_are_dropped", packets_for_a_closed_connection_are_dropped},
        {"send_failure_disconnects", send_failure_disconnects},
        {"table_full_refuses", table_full_refuses},
        {"redis_down_sends_empty_lists", redis_down_sends_empty_lists},
        {"new_user_identity_is_one", new_user_identity_is_one},
        {"user_data_request_before_login_is_ignored", user_data_request_before_login_is_ignored},
        {"user_data_request_sends_user_data", user_data_request_sends_user_data},
        {"user_ids_differ", user_ids_differ},
        {"availability_and_ping", availability_and_ping},
        {"rest_of_login_bodies", rest_of_login_bodies},
        {"default_searches_on_first_login_only", default_searches_on_first_login_only},
        {"new_user_is_a_member", new_user_is_a_member},
        {"permissions_follow_the_rank", permissions_follow_the_rank},
        {"club_period_arithmetic", club_period_arithmetic},
        {"club_shows_in_userclub_and_permissions", club_shows_in_userclub_and_permissions},
        {"achievements_from_redis", achievements_from_redis},
        {"achievement_list_follows_progress", achievement_list_follows_progress},
        {"request_achievements", request_achievements},
        {"request_credits", request_credits},
        {"friend_graph", friend_graph},
        {"request_friends_init", request_friends_init},
        {"get_friend_requests", get_friend_requests},
        {"accept_and_decline_friend_requests", accept_and_decline_friend_requests},
        {"user_changes_reach_friends", user_changes_reach_friends},
        {"messenger_packets", messenger_packets},
        {"room_categories_from_redis", room_categories_from_redis},
        {"navigator_window", navigator_window},
        {"rooms_and_navigator_search", rooms_and_navigator_search},
        {"room_models", room_models},
        {"entering_rooms", entering_rooms},
        {"walking", walking},
        {"room_actions", room_actions},
        {"progressing_an_achievement", progressing_an_achievement},
        {"rank_table", rank_table},
        {"access_values", access_values},
    };
    for (const Test& t : tests) {
        const int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
