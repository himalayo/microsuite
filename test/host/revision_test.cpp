// host_test: link hotel_core
// Protocol revisions (hotel/protocol/revision.hpp): a connection whose ClientHello names WIN63- speaks Habbo's 2026 numbers both
// ways, one that names anything else (or sends none) Nitro v1's; what 2026 has no number for is neither read nor sent; a session
// never changes revision; and the generated tables are each other's inverse.
#include <algorithm>
#include <string_view>

#include "helpers.hpp"
#include "hotel/rooms/composers.hpp"

namespace {

namespace in = hotel::packets::in;
using hotel::Revision;
using hotel::revision_tables::HeaderPair;

constexpr std::string_view WIN63 = "WIN63-202609091217";

// What a 2026 client sends for packet id: the inverse of hotel::packet_id.
uint16_t win63_in(uint16_t id) {
    for (size_t i = 0; i < hotel::revision_tables::WIN63_IN_SIZE; i++)
        if (hotel::revision_tables::WIN63_IN[i].nitro == id) return hotel::revision_tables::WIN63_IN[i].win63;
    return 0;
}

std::vector<uint8_t> hello(std::string_view production) {
    std::vector<uint8_t> body;
    put_str(body, production);
    put_str(body, "FLASH34");
    put_i32(body, 1);
    put_i32(body, 2);
    return packet_with(in::CLIENT_HELLO, body);
}

// The login packet with the header a revision gives it.
std::vector<uint8_t> login_as(Revision revision, const std::string& token) {
    std::vector<uint8_t> p = login_packet(token);
    const uint16_t header = revision == Revision::Win63 ? win63_in(in::SECURE_LOGIN) : in::SECURE_LOGIN;
    p[4] = uint8_t(header >> 8);
    p[5] = uint8_t(header);
    return p;
}

// The login packets as a connection of the revision gets them: renumbered, and without the ones it has no number for.
std::vector<uint16_t> login_headers(Revision revision) {
    std::vector<uint16_t> v = {out::SECURE_LOGIN_OK, out::USER_HOME_ROOM, out::USER_EFFECTS_LIST, out::USER_CLOTHES};
    v.insert(v.end(), LOGIN_TAIL.begin(), LOGIN_TAIL.end());
    v.push_back(out::NAVIGATOR_SAVED_SEARCHES);  // a first login
    std::vector<uint16_t> wire;
    for (uint16_t id : v)
        if (const uint16_t h = hotel::wire_header(revision, id)) wire.push_back(h);
    return wire;
}

void tables_are_each_others_inverse() {
    using namespace hotel::revision_tables;
    CHECK(WIN63_IN_SIZE > 400 && WIN63_OUT_SIZE > 400);
    CHECK(std::is_sorted(WIN63_IN, WIN63_IN + WIN63_IN_SIZE, [](auto& a, auto& b) { return a.nitro < b.nitro; }));
    CHECK(std::is_sorted(WIN63_OUT, WIN63_OUT + WIN63_OUT_SIZE, [](auto& a, auto& b) { return a.nitro < b.nitro; }));
    CHECK(std::is_sorted(WIN63_IN_BY_WIRE, WIN63_IN_BY_WIRE + WIN63_IN_SIZE, [](auto& a, auto& b) { return a.win63 < b.win63; }));
    for (size_t i = 0; i < WIN63_IN_SIZE; i++) {
        const HeaderPair& p = WIN63_IN[i];
        CHECK(p.nitro && p.win63 && hotel::packet_id(Revision::Win63, p.win63) == p.nitro);
    }
    for (size_t i = 0; i < WIN63_OUT_SIZE; i++) CHECK(hotel::wire_header(Revision::Win63, WIN63_OUT[i].nitro) == WIN63_OUT[i].win63);
    CHECK(hotel::wire_header(Revision::Nitro, out::SECURE_LOGIN_OK) == out::SECURE_LOGIN_OK);
    CHECK(hotel::packet_id(Revision::Nitro, in::SECURE_LOGIN) == in::SECURE_LOGIN);
    CHECK(hotel::packet_id(Revision::Win63, in::CLIENT_HELLO) == in::CLIENT_HELLO);  // 4000 in both
    CHECK(win63_in(in::SECURE_LOGIN) == 2154 && hotel::wire_header(Revision::Win63, out::SECURE_LOGIN_OK) != out::SECURE_LOGIN_OK);
    CHECK(hotel::revision_of(WIN63) == Revision::Win63 && hotel::revision_of("NITRO-1-6-6") == Revision::Nitro);
}

void win63_connection_speaks_win63() {
    begin();
    CHECK(hotel::on_open(g_hotel, 40));
    CHECK(hotel::on_message(g_hotel, 40, hello(WIN63)));
    CHECK(hotel::on_message(g_hotel, 40, login_as(Revision::Win63, token_for("alice"))));
    fake::run_posted();
    CHECK(headers_sent_to(40) == login_headers(Revision::Win63));
    hotel::User* alice = g_hotel.users.find_by_username("alice");
    CHECK(alice && alice->online());
    end({40});
}

void nitro_connection_is_unchanged() {
    begin();
    CHECK(hotel::on_open(g_hotel, 41));
    CHECK(hotel::on_message(g_hotel, 41, hello("NITRO-1-6-6")));
    CHECK(hotel::on_message(g_hotel, 41, login_as(Revision::Nitro, token_for("bob"))));
    fake::run_posted();
    CHECK(headers_sent_to(41) == login_headers(Revision::Nitro));
    end({41});
}

void nitro_numbers_from_a_win63_connection_are_ignored() {
    begin();
    CHECK(hotel::on_open(g_hotel, 42));
    CHECK(hotel::on_message(g_hotel, 42, hello(WIN63)));
    CHECK(hotel::on_message(g_hotel, 42, login_as(Revision::Nitro, token_for("carol"))));  // 2419: no 2026 packet the hotel knows
    fake::run_posted();
    CHECK(fake::sent.empty() && fake::closed.empty());
    hotel::User* carol = g_hotel.users.find_by_username("carol");
    CHECK(!carol || !carol->online());
    end({42});
}

void a_session_keeps_its_revision() {
    begin();
    CHECK(login(43, token_for("dave")));  // no hello: Nitro v1
    CHECK(hotel::on_message(g_hotel, 43, hello(WIN63)));
    fake::run_posted();
    fake::sent.clear();
    hotel::User* dave = g_hotel.users.find_by_username("dave");
    CHECK(dave && hotel::connection_of(*dave) && hotel::connection_of(*dave)->revision == Revision::Nitro);
    end({43});
}

// A composer's bytes as a connection of the revision gets them.
std::vector<uint8_t> composed(const hotel::Composer& c, Revision revision) {
    hotel::Writer m = hotel::Writer::measuring(revision);
    if (!c.compose(m)) return {};
    std::vector<uint8_t> bytes(m.size());
    hotel::Writer w{bytes, revision};
    return c.compose(w) ? bytes : std::vector<uint8_t>{};
}

void chat_ends_with_the_revisions_int() {
    const hotel::RoomChatComposer chat{out::ROOM_USER_TALK, 7, "héllo", 1, 2};
    const std::vector<uint8_t> nitro = composed(chat, Revision::Nitro), win63 = composed(chat, Revision::Win63);
    CHECK(nitro.size() == win63.size() && !nitro.empty());
    // [len][header][7][str][1][2][0 links][int]: the last int is the length in characters in Nitro v1, the trackingId in WIN63.
    auto last = [](const std::vector<uint8_t>& b) { return b.size() < 4 ? 0 : int32_t(uint32_t(b[b.size() - 4]) << 24 | b[b.size() - 3] << 16 | b[b.size() - 2] << 8 | b[b.size() - 1]); };
    CHECK(last(nitro) == 5 && last(win63) == -1);
    CHECK(header_of(fake::Sent{0, nitro, false}) == out::ROOM_USER_TALK && header_of(fake::Sent{0, win63, false}) == hotel::wire_header(Revision::Win63, out::ROOM_USER_TALK));
    // A packet 2026 does not have is not composed for it.
    const hotel::RoomUnitValueComposer game{out::GAME_CENTER_GAME_LIST, 1, 2};
    CHECK(!composed(game, Revision::Nitro).empty() && composed(game, Revision::Win63).empty());
}

}  // namespace

int main() {
    return run_tests({
        {"tables_are_each_others_inverse", tables_are_each_others_inverse},
        {"win63_connection_speaks_win63", win63_connection_speaks_win63},
        {"nitro_connection_is_unchanged", nitro_connection_is_unchanged},
        {"nitro_numbers_from_a_win63_connection_are_ignored", nitro_numbers_from_a_win63_connection_are_ignored},
        {"a_session_keeps_its_revision", a_session_keeps_its_revision},
        {"chat_ends_with_the_revisions_int", chat_ends_with_the_revisions_int},
    });
}
