// host_test: link hotel_core
// Protocol revisions (hotel/protocol/revision.hpp): a connection whose ClientHello names WIN63- speaks Habbo's 2026 numbers both
// ways, one that names anything else (or sends none) Nitro v1's; what 2026 has no number for is neither read nor sent; a session
// never changes revision; and the generated tables are each other's inverse.
#include <algorithm>
#include <string>
#include <string_view>

#include "core/config.hpp"
#include "helpers.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/models.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/composers.hpp"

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

// A composed packet's body: the bytes after its length and header.
std::vector<uint8_t> body_of(const hotel::Composer& c, Revision revision) {
    const std::vector<uint8_t> bytes = composed(c, revision);
    return bytes.size() < 6 ? std::vector<uint8_t>{} : std::vector<uint8_t>(bytes.begin() + 6, bytes.end());
}

std::vector<uint8_t> ints(std::initializer_list<int32_t> values) {
    std::vector<uint8_t> b;
    for (const int32_t v : values) put_i32(b, v);
    return b;
}

// The six packets whose WIN63 layout is not Nitro v1's, as nitro-next reads them: login, the user, the room opening, its owner,
// one's rights and the floor.
void win63_layouts_are_nitro_next_s() {
    CHECK(body_of(hotel::SecureLoginOKComposer{7}, Revision::Nitro).empty());
    CHECK(body_of(hotel::SecureLoginOKComposer{7}, Revision::Win63) == ints({7, 0, 7}));  // account, no login actions, identity
    const hotel::RoomIdOnWin63Composer open{out::ROOM_OPEN, 9}, owner{out::ROOM_OWNER, 9};
    CHECK(body_of(open, Revision::Nitro).empty() && body_of(open, Revision::Win63) == ints({9}));
    CHECK(body_of(owner, Revision::Nitro).empty() && body_of(owner, Revision::Win63) == ints({9}));
    CHECK(body_of(hotel::RoomRightsComposer{9, 4}, Revision::Nitro) == ints({4}));
    CHECK(body_of(hotel::RoomRightsComposer{9, 4}, Revision::Win63) == ints({9, 4}));

    hotel::User u;
    u.id = 7;
    const std::vector<uint8_t> nitro_user = body_of(hotel::UserDataComposer{u}, Revision::Nitro);
    const std::vector<uint8_t> win63_user = body_of(hotel::UserDataComposer{u}, Revision::Win63);
    // The same up to account safety locked; then trade locked, an empty name colour, no replenishes and the respect a day.
    std::vector<uint8_t> tail{0, 0, 0};
    put_i32(tail, 0);
    put_i32(tail, int32_t(hotel::User::DAILY_RESPECT));
    CHECK(win63_user.size() == nitro_user.size() + tail.size() && std::equal(nitro_user.begin(), nitro_user.end(), win63_user.begin()));
    CHECK(std::equal(tail.begin(), tail.end(), win63_user.end() - std::ptrdiff_t(tail.size())));

    const auto model = hotel::RoomModel::parse("test", "1|0|2|0|x1x\r000\r000");
    CHECK(model != nullptr);
    if (!model) return;
    const hotel::RoomHeightMapComposer floor{*model, -1};
    const std::vector<uint8_t> nitro_floor = body_of(floor, Revision::Nitro), win63_floor = body_of(floor, Revision::Win63);
    // Then no hidden areas, and the camera on the door: x, y and its height as a float (1.0f).
    std::vector<uint8_t> camera = ints({0, model->door_x(), model->door_y(), 0x3f800000});
    CHECK(model->door_z() == 1);
    CHECK(win63_floor.size() == nitro_floor.size() + camera.size() && std::equal(nitro_floor.begin(), nitro_floor.end(), win63_floor.begin()));
    CHECK(std::equal(camera.begin(), camera.end(), win63_floor.end() - std::ptrdiff_t(camera.size())));
}

// A WIN63 client has no request for the room's contents: entering, it gets them unasked, after RoomReady and the entry tile. Its
// GetFurnitureAliases (Nitro v1's heightmap request, as Arcturus reads that header) is answered with the aliases.
void win63_room_comes_unasked() {
    begin();
    CHECK(hotel::on_open(g_hotel, 44));
    CHECK(hotel::on_message(g_hotel, 44, hello(WIN63)));
    CHECK(hotel::on_message(g_hotel, 44, login_as(Revision::Win63, token_for("erin"))));
    fake::run_posted();
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    CHECK(erin != nullptr);
    if (!erin) return end({44});
    auto model = hotel::RoomModel::parse("win63_model", "1|0|2|0|x0x\r\n000\r\n000");
    CHECK(model != nullptr);
    if (!model) return end({44});
    hotel::cache_room_model(model);
    hotel::Room* room = g_hotel.rooms.create(erin->id, erin->username(), "Erin's", "", "win63_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({44});
    erin->nux = false;

    const auto from_win63 = [](uint16_t id, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        std::vector<uint8_t> p = packet_with(id, body);
        const uint16_t header = win63_in(id);
        p[4] = uint8_t(header >> 8);
        p[5] = uint8_t(header);
        CHECK(header && hotel::on_message(g_hotel, 44, p));
        fake::run_posted();
    };
    std::vector<uint8_t> enter;
    put_i32(enter, room->id);
    put_str(enter, "");
    from_win63(in::ROOM_ENTER, enter);
    const std::vector<uint16_t> got = headers_sent_to(44);
    const auto at = [&](uint16_t id) { return std::ranges::find(got, hotel::wire_header(Revision::Win63, id)) - got.begin(); };
    const auto n = std::ptrdiff_t(got.size());
    CHECK(at(out::ROOM_ENTRY_TILE) == at(out::ROOM_READY) + 1);
    CHECK(at(out::ROOM_HEIGHT_MAP) < n && at(out::ROOM_USERS) < n && at(out::ROOM_FLOOR_ITEMS) < n);
    CHECK(at(out::ROOM_EVENT) < at(out::ROOM_RELATIVE_MAP) && at(out::ROOM_RELATIVE_MAP) < at(out::ROOM_HEIGHT_MAP));
    CHECK(erin->room == room && erin->in_room());
    // The doorbell's answer to the one let in names the room first.
    if (const fake::Sent* s = sent_with(44, hotel::wire_header(Revision::Win63, out::HIDE_DOORBELL))) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == room->id && r.str().empty() && r.at_end());
    }

    from_win63(in::FURNITURE_ALIASES, {});
    CHECK(headers_sent_to(44) == std::vector<uint16_t>{hotel::wire_header(Revision::Win63, out::FURNITURE_ALIASES)});
    end({44});
}

// A composer that counts how often it is composed (measured or written).
class CountedChat : public hotel::RoomChatComposer {
public:
    using RoomChatComposer::RoomChatComposer;
    mutable int composed = 0;

protected:
    void body(hotel::Writer& w) const override {
        composed++;
        RoomChatComposer::body(w);
    }
};

// One packet for many connections is composed once for each revision they speak (measured and written: twice), and each gets the
// bytes send would have given it; a revision without the packet gets nothing.
void a_shared_packet_composes_once_per_revision() {
    begin();
    CHECK(login(45, token_for("erin")) && login(46, token_for("frank")));
    CHECK(hotel::on_open(g_hotel, 47));
    CHECK(hotel::on_message(g_hotel, 47, hello(WIN63)));
    CHECK(hotel::on_message(g_hotel, 47, login_as(Revision::Win63, token_for("gina"))));
    fake::run_posted();
    fake::sent.clear();
    std::vector<hotel::Connection*> conns;
    for (const char* name : {"erin", "frank", "gina"})
        if (hotel::User* u = g_hotel.users.find_by_username(name); u && hotel::connection_of(*u)) conns.push_back(hotel::connection_of(*u));
    CHECK(conns.size() == 3);
    if (conns.size() != 3) return end({45, 46, 47});

    const CountedChat chat{out::ROOM_USER_TALK, 7, "héllo", 1, 2};
    hotel::SharedPacket shared{chat};
    for (hotel::Connection* c : conns) CHECK(shared.send(*c));
    fake::run_posted();
    CHECK(chat.composed == 4);
    const std::vector<uint8_t> nitro = composed(chat, Revision::Nitro), win63 = composed(chat, Revision::Win63);
    for (const fake::Sent& s : fake::sent) CHECK(s.bytes == (s.conn == 47 ? win63 : nitro));
    CHECK(fake::sent.size() == 3);

    fake::sent.clear();
    const hotel::RoomUnitValueComposer game{out::GAME_CENTER_GAME_LIST, 1, 2};  // none in 2026
    hotel::SharedPacket no_win63{game};
    for (hotel::Connection* c : conns) CHECK(no_win63.send(*c) == (c->revision == Revision::Nitro));
    fake::run_posted();
    CHECK(fake::sent.size() == 2);
    end({45, 46, 47});
}

// send writes a packet straight into the arena, composed once; one longer than the arena's free space is composed again, measured
// and then written, and arrives the same. One the revision does not have is not composed at all.
void send_composes_once_unless_too_big() {
    begin();
    CHECK(login(48, token_for("hank")));
    fake::run_posted();
    fake::sent.clear();
    hotel::User* hank = g_hotel.users.find_by_username("hank");
    hotel::Connection* c = hank ? hotel::connection_of(*hank) : nullptr;
    CHECK(c);
    if (!c) return end({48});

    const CountedChat small{out::ROOM_USER_TALK, 7, "hi", 1, 2};
    CHECK(hotel::send(*c, small));
    CHECK(small.composed == 1);
    const std::string long_text(2 * core::PACKET_CHUNK, 'x');  // longer than any chunk's free space
    const CountedChat big{out::ROOM_USER_TALK, 7, long_text, 1, 2};
    CHECK(hotel::send(*c, big));
    CHECK(big.composed == 3);  // into the free space, which it overflowed; then measured, and written
    const CountedChat game{out::GAME_CENTER_GAME_LIST, 7, "hi", 1, 2};
    c->revision = Revision::Win63;  // which has no such packet
    CHECK(!hotel::send(*c, game));
    CHECK(game.composed == 0);
    c->revision = Revision::Nitro;
    fake::run_posted();
    CHECK(fake::sent.size() == 2);
    if (fake::sent.size() == 2) {
        CHECK(fake::sent[0].bytes == composed(small, Revision::Nitro));
        CHECK(fake::sent[1].bytes == composed(big, Revision::Nitro));
    }
    end({48});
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
        {"win63_layouts_are_nitro_next_s", win63_layouts_are_nitro_next_s},
        {"win63_room_comes_unasked", win63_room_comes_unasked},
        {"a_shared_packet_composes_once_per_revision", a_shared_packet_composes_once_per_revision},
        {"send_composes_once_unless_too_big", send_composes_once_unless_too_big},
    });
}
