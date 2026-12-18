// host_test: link hotel_core
// Rooms: models, entering and leaving, walking, chat and expressions, ignoring.
#include <tuple>

#include "helpers.hpp"
#include "hotel/persist/persist.hpp"
#include "hotel/rooms/settings.hpp"

namespace {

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
    // A door off the map: Arcturus has no door tile for it, and whoever entered would stand outside the map (hotel_fuzz found a walk
    // from there reading past the search's tiles).
    CHECK(!hotel::RoomModel::parse("bad", "2|1|2|0|0000000000000000"));
    CHECK(!hotel::RoomModel::parse("bad", "-1|0|2|0|00"));
    CHECK(hotel::RoomModel::parse("edge", "1|0|2|0|00"));

    // Cached while held, shared by name; gone when the last holder lets go.
    hotel::cache_room_model(m);
    CHECK(hotel::cached_room_model("t") == m && !hotel::cached_room_model("o"));
    m.reset();
    CHECK(!hotel::cached_room_model("t"));
}

// RoomStore finds rooms by id as they are created, restored and removed, and keeps them oldest first.
void finding_rooms_by_id() {
    std::vector<int32_t> changed;
    hotel::RoomStore rooms{[&changed](int32_t id) { changed.push_back(id); }};
    hotel::Room* a = rooms.create(1, "a", "A", "", "m", 0, 10, 0);
    hotel::Room* b = rooms.create(1, "a", "B", "", "m", 0, 10, 0);
    hotel::Room* c = rooms.create(2, "b", "C", "", "m", 0, 10, 0);
    CHECK(a && b && c);
    if (!a || !b || !c) return;
    CHECK(rooms.find(a->id) == a && rooms.find(b->id) == b && rooms.find(c->id) == c);
    CHECK(!rooms.find(0) && !rooms.find(-1) && !rooms.find(c->id + 1));
    const int32_t b_id = b->id;
    CHECK(rooms.remove(b_id));
    CHECK(!rooms.find(b_id) && !rooms.remove(b_id));
    CHECK(rooms.find(a->id) == a && rooms.find(c->id) == c);
    std::vector<int32_t> order;
    for (const hotel::Room& r : rooms.all()) order.push_back(r.id);
    CHECK((order == std::vector<int32_t>{a->id, c->id}));
    // Restored with its saved id: found, its id never handed out again; a taken id or one not positive is refused.
    hotel::Room* saved = rooms.restore(40);
    CHECK(saved && rooms.find(40) == saved);
    CHECK(!rooms.restore(40) && !rooms.restore(a->id) && !rooms.restore(0) && !rooms.restore(-3));
    hotel::Room* back = rooms.restore(b_id);  // a removed room's id is free to restore
    CHECK(back && rooms.find(b_id) == back);
    hotel::Room* d = rooms.create(2, "b", "D", "", "m", 0, 10, 0);
    CHECK(d && d->id == 41 && rooms.find(41) == d);
    CHECK((changed == std::vector<int32_t>{a->id, b_id, c->id, b_id, 41}));
    // By owner, in the list's order: owner 1 has A and the restored B (its owner filled in after), owner 2 has C and D.
    back->owner_id = 1;
    CHECK((rooms.rooms_of(1) == std::vector<hotel::Room*>{a, back}) && rooms.owned_by(1) == 2);
    CHECK((rooms.rooms_of(2) == std::vector<hotel::Room*>{c, d}) && rooms.owned_by(2) == 2);
    CHECK(rooms.rooms_of(0) == std::vector<hotel::Room*>{saved});  // restored, never filled in
    CHECK(rooms.remove(c->id) && (rooms.rooms_of(2) == std::vector<hotel::Room*>{d}) && rooms.owned_by(3) == 0);
    hotel::Room* e = rooms.create(3, "c", "E", "", "m", 0, 10, 0);
    CHECK(e && rooms.rooms_of(3) == std::vector<hotel::Room*>{e});
    const hotel::RoomStore& as_const = rooms;
    CHECK(as_const.find(a->id) == a && !as_const.find(b_id + 100));
}

// RoomItems keeps the order placed and finds each by id, through additions, a duplicate refused, and removals anywhere.
void room_items_by_id() {
    hotel::RoomItems items;
    for (int32_t id : {5, 9, 2, 7, 11}) CHECK(items.push_back(hotel::RoomItem{.id = id}) != nullptr);
    CHECK(items.push_back(hotel::RoomItem{.id = 9}) == nullptr && items.size() == 5);
    const auto ids = [&items] {
        std::vector<int32_t> out;
        for (const hotel::RoomItem& i : items) out.push_back(i.id);
        return out;
    };
    const auto all_found = [&items] {
        for (const hotel::RoomItem& i : items)
            if (items.find(i.id) != &i) return false;
        return true;
    };
    CHECK(all_found());
    CHECK(!items.find(3) && !items.contains(3) && items.contains(7));
    CHECK(items.erase(9) && !items.erase(9));  // from the middle: those after move up
    CHECK((ids() == std::vector<int32_t>{5, 2, 7, 11}) && all_found() && !items.find(9));
    CHECK(items.erase(5) && items.erase(11));  // first and last
    CHECK((ids() == std::vector<int32_t>{2, 7}) && all_found());
    hotel::RoomItem* back = items.push_back(hotel::RoomItem{.id = 9});  // a removed id comes back, last
    CHECK(back && back == &items.back() && (ids() == std::vector<int32_t>{2, 7, 9}) && all_found());
    items.clear();
    CHECK(items.empty() && !items.find(2));
}

// RoomUnits counts its users as units come and go, pets' and bots' not among them.
void room_units_count_users() {
    hotel::User a, b;
    hotel::RoomUnits units;
    hotel::RoomUnit pet;
    pet.pet_id = 4;
    hotel::RoomUnit ua;
    ua.user = &a;
    hotel::RoomUnit ub;
    ub.user = &b;
    units.push_back(pet);
    CHECK(units.user_count() == 0 && units.size() == 1);
    units.push_back(ua);
    units.push_back(ub);
    CHECK(units.user_count() == 2 && units.size() == 3);
    CHECK(units.erase_if([](const hotel::RoomUnit& u) { return !u.is_user(); }) == 1);
    CHECK(units.user_count() == 2 && units[0].user == &a && units[1].user == &b);
    CHECK(units.erase_if([&a](const hotel::RoomUnit& u) { return u.user == &a; }) == 1);
    CHECK(units.user_count() == 1 && units.size() == 1 && units[0].user == &b);
    CHECK(units.erase_if([](const hotel::RoomUnit&) { return false; }) == 0 && units.user_count() == 1);
    CHECK(units.erase_if([](const hotel::RoomUnit&) { return true; }) == 1 && units.user_count() == 0 && units.empty());
}

void entering_rooms() {
    namespace in = hotel::packets::in;
    hotel::RoomStore& rooms = g_hotel.rooms;
    begin();
    CHECK(login(70, token_for("erin")));
    CHECK(login(71, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    hotel::User* frank = g_hotel.users.find_by_username("frank");
    CHECK(erin && frank);
    if (!erin || !frank) return end({70, 71});
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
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
    hotel::Room* room = rooms.create(erin->id, erin->username(), "Erin's", "", "test_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({70, 71});
    const int32_t id = room->id;
    erin->nux = false;  // the new-user tour not begun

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
    CHECK(frank->room_state.loading_room == id && !frank->room && room->model_data == model);
    CHECK(room->loading == std::vector<int32_t>{frank->id});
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
        // No tile is 32767, a tile (the door too) its height * 256.
        CHECK(tiles == (std::vector<int16_t>{32767, 0, 32767, 0, 0, 0, 0, 0, 256}) && r.at_end());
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
        CHECK(r.i32() == frank->achievement_score() && r.boolean() && r.at_end());
    }
    if (const fake::Sent* s = sent_with(71, out::ROOM_USER_STATUS)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.i32() == 0 && r.i32() == 1 && r.i32() == 0 && r.str() == "0.0" && r.i32() == 2 && r.i32() == 2);
        CHECK(r.str() == "/flatctrl 0/" && r.at_end());
    }
    CHECK(frank->room == room && frank->room_state.loading_room == 0 && frank->in_room() && room->user_count() == 1);
    CHECK(room->loading.empty());
    send_from(71, in::ROOM_ENTRY_DATA, {});  // entered already: nothing more
    CHECK(fake::sent.empty());

    // The owner comes in: owner and moderator rights for them; frank sees them arrive. First frank, in the room, is told erin is
    // not at its doorbell, as Arcturus tells a room of everyone who asks to enter it.
    send_from(70, in::ROOM_ENTER, enter_body(id, ""));
    CHECK(headers_sent_to(71) == std::vector<uint16_t>{out::HIDE_DOORBELL});
    if (const fake::Sent* s = sent_with(71, out::HIDE_DOORBELL)) {
        BodyReader r{s->bytes};
        CHECK(r.str() == "erin" && r.at_end());
    }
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
    // Their own room, entered for the first time: the new-user tour's first help bubble, last; not again after.
    {
        std::vector<uint16_t> own = headers_sent_to(70);
        CHECK(!own.empty() && own.back() == out::IN_CLIENT_LINK && erin->nux);
        if (const fake::Sent* s = sent_with(70, out::IN_CLIENT_LINK)) {
            BodyReader r{s->bytes};
            CHECK(r.str() == "helpBubble/add/BOTTOM_BAR_RECEPTION/This is the reception button, it will take you to the hotelview." &&
                  r.at_end());
        }
    }
    // The next tick has both units' status, to both: each entered since the last one (Arcturus's refreshRightsForHabbo marks
    // them). The tick after, nothing.
    fake::sent.clear();
    hotel::cycle_rooms(g_hotel);
    fake::run_posted();
    for (int fd : {70, 71}) {
        CHECK(headers_sent_to(fd) == std::vector<uint16_t>{out::ROOM_USER_STATUS});
        if (const fake::Sent* s = sent_with(fd, out::ROOM_USER_STATUS)) CHECK(BodyReader{s->bytes}.i32() == 2);
    }
    fake::sent.clear();
    hotel::cycle_rooms(g_hotel);
    fake::run_posted();
    CHECK(fake::sent.empty());

    // Back to the hotel view: HotelView, and the others see the unit go.
    send_from(71, in::HOTEL_VIEW, {});
    CHECK(headers_sent_to(71) == std::vector<uint16_t>{out::HOTEL_VIEW});
    CHECK(headers_sent_to(70) == std::vector<uint16_t>{out::ROOM_USER_REMOVE});
    if (const fake::Sent* s = sent_with(70, out::ROOM_USER_REMOVE)) CHECK(BodyReader{s->bytes}.str() == "0");
    CHECK(!frank->room && !frank->in_room() && room->user_count() == 1);

    // Locked: the doorbell rings for erin, in the room with rights; frank waits at it. Turned away: denied, to the hotel view.
    room->state = hotel::RoomState::Locked;
    const auto answer = [](std::string_view name, bool let_in) {
        std::vector<uint8_t> b;
        put_str(b, name);
        b.push_back(let_in ? 1 : 0);
        return b;
    };
    send_from(71, in::ROOM_ENTER, enter_body(id, ""));
    CHECK(headers_sent_to(71) == std::vector<uint16_t>{out::DOORBELL} && frank->room_state.room_queue == id);
    if (const fake::Sent* s = sent_with(71, out::DOORBELL)) CHECK(BodyReader{s->bytes}.str().empty());
    CHECK(headers_sent_to(70) == (std::vector<uint16_t>{out::HIDE_DOORBELL, out::DOORBELL}));
    if (const fake::Sent* s = sent_with(70, out::DOORBELL)) CHECK(BodyReader{s->bytes}.str() == "frank");
    send_from(70, in::ROOM_DOORBELL, answer("frank", false));
    CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::ROOM_ACCESS_DENIED, out::HOTEL_VIEW}) && frank->room_state.room_queue == 0);
    CHECK(headers_sent_to(70) == std::vector<uint16_t>{out::HIDE_DOORBELL});
    send_from(70, in::ROOM_DOORBELL, answer("frank", true));  // no longer waiting: nothing
    CHECK(fake::sent.empty());
    // Let in: past the lock, into the room.
    send_from(71, in::ROOM_ENTER, enter_body(id, ""));
    send_from(70, in::ROOM_DOORBELL, answer("frank", true));
    CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::HIDE_DOORBELL, out::HIDE_DOORBELL, out::ROOM_OPEN, out::ROOM_READY,
                                                       out::ROOM_PAINT, out::ROOM_RIGHTS, out::ROOM_SCORE, out::ROOM_EVENT}));
    CHECK(frank->room_state.loading_room == id && frank->room_state.room_queue == 0);
    send_from(71, in::HOTEL_VIEW, {});
    // With nobody in it with rights, nobody to answer: denied at once.
    send_from(70, in::HOTEL_VIEW, {});
    send_from(71, in::ROOM_ENTER, enter_body(id, ""));
    CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::ROOM_ACCESS_DENIED, out::HOTEL_VIEW}));
    send_from(70, in::ROOM_ENTER, enter_body(id, ""));
    send_from(70, in::ROOM_ENTRY_DATA, {});
    CHECK(erin->room == room);
    room->state = hotel::RoomState::Password;
    room->password = "Secret";
    send_from(71, in::ROOM_ENTER, enter_body(id, "nope"));
    CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::GENERIC_ERROR, out::HOTEL_VIEW}));
    if (const fake::Sent* s = sent_with(71, out::GENERIC_ERROR)) CHECK(BodyReader{s->bytes}.i32() == -100002);
    send_from(71, in::ROOM_ENTER, enter_body(id, "sECRET"));
    CHECK(headers_sent_to(71).size() == 7 && frank->room_state.loading_room == id);
    CHECK(room->loading == std::vector<int32_t>{frank->id});
    send_from(71, in::HOTEL_VIEW, {});  // gives up while loading
    CHECK(frank->room_state.loading_room == 0 && !frank->room && room->loading.empty());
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
    CHECK(frank->room_state.loading_room == 0);
    room->users_max = 25;
    send_from(71, in::ROOM_ENTER, enter_body(999, ""));  // no such room
    CHECK(fake::sent.empty());

    // A model Redis has to give: none here, so back to the hotel view.
    hotel::Room* other = rooms.create(frank->id, frank->username(), "Frank's", "", "not_cached", 1, 25, 0);
    CHECK(other != nullptr);
    if (other) {
        send_from(71, in::ROOM_ENTER, enter_body(other->id, ""));
        CHECK(headers_sent_to(71) == (std::vector<uint16_t>{out::HIDE_DOORBELL, out::HOTEL_VIEW}));
        CHECK(frank->room_state.loading_room == 0 && !other->model_data);
    }

    // Entering another room leaves the first.
    send_from(71, in::ROOM_ENTER, enter_body(id, ""));
    send_from(71, in::ROOM_ENTRY_DATA, {});
    CHECK(frank->room == room && room->user_count() == 2);
    hotel::Room* third = rooms.create(frank->id, frank->username(), "Third", "", "test_model", 1, 25, 0);
    CHECK(third != nullptr);
    if (third) {
        send_from(71, in::ROOM_ENTER, enter_body(third->id, ""));
        CHECK(headers_sent_to(70) == std::vector<uint16_t>{out::ROOM_USER_REMOVE} && room->user_count() == 1);
        send_from(71, in::ROOM_ENTRY_DATA, {});
        CHECK(frank->room == third && third->model_data == room->model_data);  // one model, shared
    }

    // Going offline leaves the room.
    hotel::on_closed(g_hotel, 71);
    fake::run_posted();
    CHECK(!frank->room && !frank->in_room() && (!third || third->user_count() == 0));
    CHECK(!third || !third->model_data);  // nobody in it: let go of its model

    // Deleting a room puts everyone in it back at the hotel view, and its furniture back in its owner's inventory.
    send_from(70, in::DELETE_ROOM, i32_body(id));
    CHECK(headers_sent_to(70) == (std::vector<uint16_t>{out::HOTEL_VIEW, out::ADD_HABBO_ITEM}));
    CHECK(!erin->room && !rooms.find(id));

    while (!rooms.all().empty()) rooms.remove(rooms.all().front().id);
    end({70});
}

void walking() {
    namespace in = hotel::packets::in;
    hotel::RoomStore& rooms = g_hotel.rooms;
    // The door at (0, 0); a wall across row 1; a slope at (2, 3) and (2, 4).
    auto model = hotel::RoomModel::parse("walk_model", "0|0|2|0|00000\r\n0xxx0\r\n00000\r\n00100\r\n00200");
    CHECK(model != nullptr);
    if (!model) return;
    hotel::cache_room_model(model);
    hotel::Room* room = rooms.create(1, "", "Walk", "", "walk_model", 1, 25, 0);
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
            r.units.push_back(u);
            r.units.push_back(other);
            CHECK(hotel::find_path(r, r.units[0], 5, 0) == (std::vector<uint16_t>{5, 4, 3}));
            CHECK(hotel::find_path(r, r.units[0], 3, 0).empty());  // but not onto them
        }
        // In the open, diagonally towards the goal first, then straight, as Arcturus's A*: (0, 0) to (3, 1) by (1, 1), and back
        // by (2, 0).
        auto field = hotel::RoomModel::parse("field", "0|0|2|0|00000\r\n00000\r\n00000");
        CHECK(field != nullptr);
        if (field) {
            hotel::Room r;
            r.model_data = field;
            hotel::RoomUnit u;
            r.units.push_back(u);
            CHECK(hotel::find_path(r, r.units[0], 3, 1) == (std::vector<uint16_t>{at(3, 1), at(2, 1), at(1, 1)}));
            r.units[0].x = 3;
            r.units[0].y = 1;
            CHECK(hotel::find_path(r, r.units[0], 0, 0) == (std::vector<uint16_t>{at(0, 0), at(1, 0), at(2, 0)}));
        }
    }

    // In a room: one step a tick, everyone told, from the tile being left.
    begin();
    CHECK(login(80, token_for("erin")));
    CHECK(login(81, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    hotel::User* frank = g_hotel.users.find_by_username("frank");
    CHECK(erin && frank);
    if (!erin || !frank) return end({80, 81});
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
        fake::run_posted();
    };
    const auto walk_to = [&](int fd, int32_t x, int32_t y) {
        std::vector<uint8_t> b = i32_body(x);
        put_i32(b, y);
        send_from(fd, in::WALK, b);
    };
    const auto tick = [] {
        fake::sent.clear();
        hotel::cycle_rooms(g_hotel);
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
    CHECK(statuses(80).size() == 2);  // both just came in: their status, once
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
    // Clicks: nothing found in the handler; the path is found in the rooms' background work, the last click's only, before the tick.
    hotel::RoomUnit* fu = room->unit_of(*frank);
    for (const auto [x, y] : {std::pair{0, 2}, std::pair{2, 3}}) {
        std::vector<uint8_t> b = i32_body(x);
        put_i32(b, y);
        CHECK(hotel::on_message(g_hotel, 81, packet_with(in::WALK, b)));
    }
    CHECK(fu->path.empty() && fu->wanted == std::make_pair(2, 3) && fu->goal_x == 2 && fu->goal_y == 4);
    fake::run_posted();
    CHECK(!fu->wanted && fu->goal_x == 2 && fu->goal_y == 3 && fu->path.size() == 1);
    tick();
    st = statuses(80);
    CHECK(st.size() == 1 && st[0].status == "/flatctrl 0/mv 2,3,1.0/" && !fu->wanted && fu->goal_y == 3);
    tick();
    tick();
    CHECK(fake::sent.empty());
    // A click, then sitting down before the tick: the sit stops the walk, as Arcturus's stopWalking.
    walk_to(81, 2, 4);
    send_from(81, in::SIT, {});
    CHECK(!fu->wanted && fu->sitting);
    tick();
    for (const Status& s : statuses(80)) CHECK(s.status.find("mv") == std::string::npos);
    CHECK(fu->x == 2 && fu->y == 3 && fu->sitting);
    tick();
    // Malformed: closed.
    CHECK(!hotel::on_message(g_hotel, 81, packet_with(in::WALK, i32_body(1))));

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

    hotel::leave_room(g_hotel, *frank, false);
    while (!rooms.all().empty()) rooms.remove(rooms.all().front().id);
    end({80, 81});
}

void room_actions() {
    namespace in = hotel::packets::in;
    hotel::RoomStore& rooms = g_hotel.rooms;
    auto model = hotel::RoomModel::parse("chat_model", "0|0|2|0|00000\r\n00000\r\n00000");
    CHECK(model != nullptr);
    if (!model) return;
    hotel::cache_room_model(model);
    begin();
    CHECK(login(82, token_for("erin")));
    CHECK(login(83, token_for("frank")));
    fake::run_posted();
    hotel::User* gina = g_hotel.users.find_by_username("erin");
    hotel::User* hank = g_hotel.users.find_by_username("frank");
    CHECK(gina && hank);
    if (!gina || !hank) return end({82, 83});
    hotel::Room* room = rooms.create(gina->id, gina->username(), "Chat", "", "chat_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({82, 83});
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
        fake::run_posted();
    };
    const auto tick = [] {
        fake::sent.clear();
        hotel::cycle_rooms(g_hotel);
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
    hank->room_state.chat_counter = 0;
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
    gina->room_state.chat_counter = hank->room_state.chat_counter = 0;
    // Whisper: to its target and back to its sender; to nobody, or without a message, not at all.
    send_from(83, in::WHISPER, chat_body("ERIN psst :(", 0));
    c = chat_to(82, out::ROOM_USER_WHISPER);
    CHECK(c.unit == 1 && c.text == "psst :(" && c.emotion == 4 && chat_to(83, out::ROOM_USER_WHISPER).text == "psst :(");
    send_from(83, in::WHISPER, chat_body("nobody psst", 0));
    CHECK(fake::sent.empty());
    send_from(83, in::WHISPER, chat_body("erin", 0));
    CHECK(fake::sent.empty());
    // Flood: the sixth message in a row mutes for 30 s and 30 more for each time squared; muted, nothing is said.
    hank->room_state.chat_counter = 0;
    for (int i = 0; i < 5; i++) send_from(83, in::TALK, chat_body("spam", 0));
    CHECK(sent_with(82, out::ROOM_USER_TALK));
    send_from(83, in::TALK, chat_body("spam", 0));
    CHECK(!sent_with(82, out::ROOM_USER_TALK));
    const fake::Sent* flood = sent_with(83, out::FLOOD_COUNTER);
    const fake::Sent* muted = sent_with(83, out::MUTED_WHISPER);
    CHECK(flood && muted && hank->room_state.chat_counter == 0);
    if (flood) CHECK(BodyReader{flood->bytes}.i32() == 60);
    send_from(83, in::TALK, chat_body("let me", 0));
    CHECK(fake::sent.empty());
    hank->room_state.mute_end_s = 0;
    hank->room_state.muted_count = 0;
    // The owner is never flood muted; the count goes down one a second, every other tick.
    for (int i = 0; i < 7; i++) send_from(82, in::TALK, chat_body("mine", 0));
    CHECK(sent_with(83, out::ROOM_USER_TALK) && gina->room_state.chat_counter == 7);
    tick();
    tick();
    CHECK(gina->room_state.chat_counter == 6);
    gina->room_state.chat_counter = 0;
    // A rank with a prefix: the name changes around the message.
    const hotel::Rank* member = &hank->rank();
    hank->set_rank(*hotel::find_rank(7));
    send_from(83, in::SHOUT, chat_body("hear ye", 0));
    CHECK(headers_sent_to(82) == (std::vector<uint16_t>{out::ROOM_UNIT_IDLE, out::ROOM_USER_TYPING, out::ROOM_USER_NAME_CHANGED,
                                                        out::ROOM_USER_SHOUT, out::ROOM_USER_NAME_CHANGED}));
    if (const fake::Sent* s = sent_with(82, out::ROOM_USER_NAME_CHANGED)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == hank->id && r.i32() == 1 && r.str() == "[<font color=\"#A1A1A1\">ADM</font>] frank" && r.at_end());
    }
    hank->set_rank(*member);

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

    hotel::leave_room(g_hotel, *gina, false);
    while (!rooms.all().empty()) rooms.remove(rooms.all().front().id);
    gina->room_state.chat_counter = hank->room_state.chat_counter = 0;
    end({82, 83});
}

// hotel::remove_user: out of the room and logged out, friendships gone, then forgotten; nothing left pointing at them.
// Ignoring someone in the room: told, their chat no longer sent, told again on entering; unignoring.
void ignoring() {
    namespace in = hotel::packets::in;
    begin();
    CHECK(login(86, token_for("ivy")));
    CHECK(login(87, token_for("jack")));
    fake::run_posted();
    hotel::User* ivy = g_hotel.users.find_by_username("ivy");
    hotel::User* jack = g_hotel.users.find_by_username("jack");
    CHECK(ivy && jack);
    if (!ivy || !jack) return end({86, 87});
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
        fake::run_posted();
    };
    const auto name_body = [](std::string_view name) {
        std::vector<uint8_t> b;
        put_str(b, name);
        return b;
    };
    const auto results_to = [](int fd) {  // the IgnoreResults fd got: result, name
        std::vector<std::pair<int32_t, std::string>> out;
        for (const fake::Sent& s : fake::sent) {
            if (s.conn != fd || header_of(s) != out::IGNORE_RESULT) continue;
            BodyReader r{s.bytes};
            const int32_t result = r.i32();
            out.emplace_back(result, r.str());
            CHECK(r.at_end());
        }
        return out;
    };
    using Results = std::vector<std::pair<int32_t, std::string>>;
    auto model = hotel::RoomModel::parse("ignore_model", "0|0|2|0|000\r\n000");
    CHECK(model != nullptr);
    if (!model) return end({86, 87});
    hotel::cache_room_model(model);
    hotel::Room* room = g_hotel.rooms.create(ivy->id, ivy->username(), "Ivy's", "", "ignore_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({86, 87});
    ivy->nux = true;
    std::vector<uint8_t> enter = i32_body(room->id);
    put_str(enter, "");
    const auto enter_room = [&](int fd) {
        send_from(fd, in::ROOM_ENTER, enter);
        send_from(fd, in::FURNITURE_ALIASES, {});
    };

    send_from(86, in::IGNORE_USER, name_body("jack"));  // not in her room: nothing
    CHECK(fake::sent.empty() && ivy->ignored.empty());
    enter_room(86);
    enter_room(87);
    send_from(86, in::IGNORE_USER, name_body("ivy"));  // herself: nothing
    CHECK(fake::sent.empty());
    send_from(86, in::IGNORE_USER, name_body("jack"));
    CHECK(results_to(86) == (Results{{1, "jack"}}) && ivy->ignored == std::vector<int32_t>{jack->id});
    send_from(86, in::IGNORE_USER, name_body("jack"));  // again: said again, kept once
    CHECK(results_to(86) == (Results{{1, "jack"}}) && ivy->ignored.size() == 1);

    std::vector<uint8_t> talk;
    put_str(talk, "hello");
    put_i32(talk, 0);
    send_from(87, in::TALK, talk);
    CHECK(sent_with(87, out::ROOM_USER_TALK) && !sent_with(86, out::ROOM_USER_TALK));
    send_from(86, in::TALK, talk);  // the other way still goes
    CHECK(sent_with(87, out::ROOM_USER_TALK) && sent_with(86, out::ROOM_USER_TALK));

    // Entering again: each is told whom they ignore, and who ignores them is not.
    send_from(87, in::ROOM_ENTER, enter);
    send_from(87, in::FURNITURE_ALIASES, {});
    CHECK(results_to(86) == (Results{{1, "jack"}}) && results_to(87).empty());
    send_from(86, in::ROOM_ENTER, enter);
    send_from(86, in::FURNITURE_ALIASES, {});
    CHECK(results_to(86) == (Results{{1, "jack"}}) && results_to(87).empty());

    send_from(86, in::UNIGNORE_USER, name_body("jack"));
    CHECK(results_to(86) == (Results{{3, "jack"}}) && ivy->ignored.empty());
    send_from(87, in::TALK, talk);
    CHECK(sent_with(86, out::ROOM_USER_TALK));
    CHECK(!hotel::on_message(g_hotel, 86, packet_with(in::IGNORE_USER, {0, 9})));  // cut short
    end({86, 87});
}

void removing_a_user() {
    namespace in = hotel::packets::in;
    begin();
    const std::string ivan_token = token_for("ivan");
    CHECK(login(90, ivan_token));
    CHECK(login(91, token_for("judy")));
    fake::run_posted();
    hotel::User* ivan = g_hotel.users.find_by_username("ivan");
    hotel::User* judy = g_hotel.users.find_by_username("judy");
    CHECK(ivan && judy);
    if (!ivan || !judy) return end({90, 91});
    CHECK(g_hotel.friends.befriend(ivan->id, judy->id));
    auto model = hotel::RoomModel::parse("remove_model", "1|0|2|0|x0x\r\n000\r\n001");
    CHECK(model != nullptr);
    if (!model) return end({90, 91});
    hotel::cache_room_model(model);
    hotel::Room* room = g_hotel.rooms.create(judy->id, judy->username(), "Judy's", "", "remove_model", 1, 25, 0);
    for (const int fd : {91, 90}) {  // the owner first
        std::vector<uint8_t> enter;
        put_i32(enter, room->id);
        put_str(enter, "");
        CHECK(hotel::on_message(g_hotel, fd, packet_with(in::ROOM_ENTER, enter)));
        CHECK(hotel::on_message(g_hotel, fd, request_packet(in::ROOM_ENTRY_DATA)));
    }
    fake::run_posted();
    CHECK(room->units.size() == 2 && ivan->room == room);

    // Not while anything points at them.
    CHECK(!g_hotel.users.remove(ivan->ref()));
    CHECK(g_hotel.users.find_by_username("ivan") == ivan);

    const hotel::UserRef ref = ivan->ref();
    const size_t users_before = g_hotel.users.size();
    // A listener added after the hotel's own runs last, with the user still in the store and already let go of.
    int told = 0;
    CHECK(g_hotel.events.listen<hotel::UserRemoving>([&told, ref](hotel::Hotel& h, const hotel::UserRemoving& e) {
        if (e.user.ref() != ref) return;
        told++;
        CHECK(h.users.find(ref) == &e.user && !e.user.room && !e.user.connection);
        CHECK(h.friends.friend_count(ref.id) == 0);
    }));
    fake::sent.clear();
    fake::closed.clear();
    CHECK(hotel::remove_user(g_hotel, ref));
    fake::run_posted();
    CHECK(g_hotel.users.find(ref) == nullptr && g_hotel.users.find_by_username("ivan") == nullptr);
    CHECK(g_hotel.users.size() == users_before - 1 && told == 1);
    CHECK(!g_hotel.friends.are_friends(ref.id, judy->id) && g_hotel.friends.friend_count(judy->id) == 0);
    CHECK(room->units.size() == 1 && room->units[0].user == judy);
    CHECK(fake::closed == std::vector<int>{90});
    // Judy sees them leave the room and her friend list.
    CHECK(headers_sent_to(91) == (std::vector<uint16_t>{out::ROOM_USER_REMOVE, out::UPDATE_FRIEND}));
    CHECK(headers_sent_to(90).empty());
    CHECK(!hotel::remove_user(g_hotel, ref));  // already gone

    // Until its socket closes, the connection is ignored, the login packet included.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 90, request_packet(in::USER_DATA_REQUEST)));
    CHECK(hotel::on_message(g_hotel, 90, login_packet(ivan_token)));
    fake::run_posted();
    CHECK(fake::sent.empty());
    hotel::on_closed(g_hotel, 90);

    // The session lasts: logging in with it again makes a new user, with a new id.
    CHECK(login(92, ivan_token));
    fake::run_posted();
    const hotel::User* again = g_hotel.users.find_by_username("ivan");
    CHECK(again && again->id != ref.id && g_hotel.users.find(ref) == nullptr);

    hotel::leave_room(g_hotel, *judy, false);
    g_hotel.rooms.remove(room->id);
    end({91, 92});
}

// Rights, kicks, bans, mutes: kate owns the room; leo and mia visit.
void rights_and_bans() {
    namespace in = hotel::packets::in;
    begin();
    CHECK(login(100, token_for("kate")));
    CHECK(login(101, token_for("leo")));
    CHECK(login(102, token_for("mia")));
    fake::run_posted();
    hotel::User* kate = g_hotel.users.find_by_username("kate");
    hotel::User* leo = g_hotel.users.find_by_username("leo");
    hotel::User* mia = g_hotel.users.find_by_username("mia");
    CHECK(kate && leo && mia);
    if (!kate || !leo || !mia) return end({100, 101, 102});
    auto model = hotel::RoomModel::parse("rights_model", "1|0|2|0|x0x\r\n000\r\n000\r\n000");
    CHECK(model != nullptr);
    if (!model) return end({100, 101, 102});
    hotel::cache_room_model(model);
    hotel::Room* room = g_hotel.rooms.create(kate->id, kate->username(), "Kate's", "", "rights_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({100, 101, 102});
    const int32_t id = room->id;
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
        fake::run_posted();
    };
    const auto enter = [&](int fd) {
        std::vector<uint8_t> b = i32_body(id);
        put_str(b, "");
        send_from(fd, in::ROOM_ENTER, b);
        send_from(fd, in::ROOM_ENTRY_DATA, {});
    };
    const auto rights_level = [](int fd) {
        const fake::Sent* s = sent_with(fd, out::ROOM_RIGHTS);
        return s ? BodyReader{s->bytes}.i32() : -1;
    };
    for (int fd : {100, 101, 102}) enter(fd);
    CHECK(room->user_count() == 3);

    // Giving leo rights: his level is 1, the room is told.
    send_from(100, in::ROOM_GIVE_RIGHTS, i32_body(leo->id));
    CHECK(room->rights == std::vector<int32_t>{leo->id} && rights_level(101) == 1 && room->unit_of(*leo)->rights_level == 1);
    for (int fd : {100, 101, 102})
        if (const fake::Sent* s = sent_with(fd, out::ROOM_RIGHTS_LIST_ADD)) {
            BodyReader r{s->bytes};
            CHECK(r.i32() == id && r.i32() == leo->id && r.str() == "leo" && r.at_end());
        } else {
            CHECK(!"rights added sent to everyone");
        }
    send_from(100, in::ROOM_GIVE_RIGHTS, i32_body(leo->id));  // has them: nothing
    CHECK(fake::sent.empty());
    send_from(101, in::ROOM_GIVE_RIGHTS, i32_body(mia->id));  // not the owner: nothing
    CHECK(fake::sent.empty() && room->rights.size() == 1);
    send_from(100, in::ROOM_RIGHTS_LIST, {});
    if (const fake::Sent* s = sent_with(100, out::ROOM_RIGHTS_LIST)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == id && r.i32() == 1 && r.i32() == leo->id && r.str() == "leo" && r.at_end());
    }
    send_from(101, in::ROOM_RIGHTS_LIST, {});  // only for the owner
    CHECK(fake::sent.empty());

    // Taking them: the room told, his level back to 0.
    {
        std::vector<uint8_t> b = i32_body(1);
        put_i32(b, leo->id);
        send_from(100, in::ROOM_TAKE_RIGHTS, b);
    }
    CHECK(room->rights.empty() && rights_level(101) == 0 && room->unit_of(*leo)->rights_level == 0);
    CHECK(sent_with(102, out::ROOM_RIGHTS_LIST_REMOVE) != nullptr);
    // Giving them up oneself.
    send_from(100, in::ROOM_GIVE_RIGHTS, i32_body(mia->id));
    send_from(102, in::ROOM_TAKE_OWN_RIGHTS, i32_body(id));
    CHECK(room->rights.empty() && rights_level(102) == 0);
    // Everyone's at once: told 0, but their unit keeps its level, so the refresh after gives it back (as Arcturus).
    send_from(100, in::ROOM_GIVE_RIGHTS, i32_body(mia->id));
    send_from(100, in::ROOM_TAKE_ALL_RIGHTS, i32_body(id));
    CHECK(room->rights.empty());
    {
        std::vector<int32_t> levels;
        for (const fake::Sent& x : fake::sent)
            if (x.conn == 102 && header_of(x) == out::ROOM_RIGHTS) levels.push_back(BodyReader{x.bytes}.i32());
        CHECK(levels == (std::vector<int32_t>{0, 1}));
    }
    send_from(102, in::HOTEL_VIEW, {});
    enter(102);
    CHECK(room->unit_of(*mia)->rights_level == 0);

    // Muting mia for 2 minutes: she is told, and nothing she says is heard.
    {
        std::vector<uint8_t> b = i32_body(mia->id);
        put_i32(b, id);
        put_i32(b, 2);
        send_from(100, in::ROOM_MUTE_USER, b);
    }
    if (const fake::Sent* s = sent_with(102, out::USER_MUTED)) CHECK(BodyReader{s->bytes}.i32() == 120);
    {
        std::vector<uint8_t> b;
        put_str(b, "hello");
        put_i32(b, 0);
        send_from(102, in::TALK, b);
        // As Arcturus: she stops typing for everyone, and is told she is muted; nobody hears her.
        CHECK(sent_with(102, out::USER_MUTED) && sent_with(100, out::ROOM_USER_TYPING) && !sent_with(100, out::ROOM_USER_TALK));
        send_from(101, in::TALK, b);  // leo is heard
        CHECK(sent_with(100, out::ROOM_USER_TALK) != nullptr);
        // The room muted: leo, without rights, is not heard; kate is.
        send_from(100, in::ROOM_MUTE, {});
        if (const fake::Sent* s = sent_with(100, out::ROOM_MUTED)) CHECK(BodyReader{s->bytes}.boolean());
        send_from(101, in::TALK, b);
        CHECK(sent_with(100, out::ROOM_USER_TYPING) && !sent_with(100, out::ROOM_USER_TALK));
        send_from(100, in::TALK, b);
        CHECK(sent_with(101, out::ROOM_USER_TALK) != nullptr);
        send_from(100, in::ROOM_MUTE, {});
        CHECK(!room->muted);
    }

    // Kicking leo, standing at the door: out at once, told why.
    send_from(100, in::ROOM_KICK, i32_body(leo->id));
    CHECK(!leo->room && headers_sent_to(101) == (std::vector<uint16_t>{out::GENERIC_ERROR, out::HOTEL_VIEW}));
    if (const fake::Sent* s = sent_with(101, out::GENERIC_ERROR)) CHECK(BodyReader{s->bytes}.i32() == 4008);
    CHECK(sent_with(100, out::ROOM_USER_REMOVE) != nullptr);
    // Further in: walked to the door, and out when he gets there. (kate and mia step off it first.)
    enter(101);
    for (const auto& [fd, x, y] : {std::tuple{100, 0, 2}, std::tuple{102, 2, 2}, std::tuple{101, 1, 3}}) {
        std::vector<uint8_t> b = i32_body(x);
        put_i32(b, y);
        send_from(fd, in::WALK, b);
        for (int i = 0; i < 5; i++) hotel::cycle_rooms(g_hotel);
    }
    CHECK(room->unit_of(*leo)->y == 3);
    send_from(100, in::ROOM_KICK, i32_body(leo->id));
    CHECK(leo->room == room);
    for (int i = 0; i < 6 && leo->room; i++) hotel::cycle_rooms(g_hotel);
    fake::run_posted();
    CHECK(!leo->room);
    send_from(101, in::ROOM_KICK, i32_body(kate->id));  // no rights: nothing
    CHECK(kate->room == room);

    // Banning mia for an hour: out at once, told she is banned; she cannot come back; the owner sees the ban and lifts it.
    {
        std::vector<uint8_t> b = i32_body(mia->id);
        put_i32(b, id);
        put_str(b, "RWUAM_BAN_USER_HOUR");
        send_from(100, in::ROOM_BAN, b);
    }
    const int32_t mia_unit = mia->room_state.removed_from.unit_id;
    CHECK(!mia->room && room->bans.size() == 1 && headers_sent_to(102) == std::vector<uint16_t>{out::ROOM_ENTER_ERROR});
    CHECK(mia->room_state.removed_from.room_id == id && sent_with(100, out::ROOM_USER_REMOVE) != nullptr);
    if (const fake::Sent* s = sent_with(102, out::ROOM_ENTER_ERROR)) CHECK(BodyReader{s->bytes}.i32() == 4);
    {
        // As Arcturus, whose ban leaves the room as hers: trying again takes her out of it once more, which the room hears.
        std::vector<uint8_t> b = i32_body(id);
        put_str(b, "");
        send_from(102, in::ROOM_ENTER, b);
        CHECK(headers_sent_to(102) == std::vector<uint16_t>{out::ROOM_ENTER_ERROR} && mia->room_state.loading_room == 0);
        if (const fake::Sent* s = sent_with(100, out::ROOM_USER_REMOVE)) CHECK(BodyReader{s->bytes}.str() == std::to_string(mia_unit));
        else CHECK(!"removed again");
        CHECK(mia->room_state.removed_from.room_id == 0);
        send_from(102, in::ROOM_ENTER, b);  // only once
        CHECK(sent_with(100, out::ROOM_USER_REMOVE) == nullptr);
    }
    send_from(100, in::ROOM_BAN_LIST, i32_body(id));
    if (const fake::Sent* s = sent_with(100, out::ROOM_BAN_LIST)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == id && r.i32() == 1 && r.i32() == mia->id && r.str() == "mia" && r.at_end());
    } else {
        CHECK(!"the ban list");
    }
    {
        std::vector<uint8_t> b = i32_body(mia->id);
        put_i32(b, id);
        send_from(100, in::ROOM_UNBAN, b);
    }
    CHECK(room->bans.empty() && sent_with(100, out::ROOM_UNBANNED) != nullptr);
    send_from(100, in::ROOM_BAN_LIST, i32_body(id));  // none: nothing at all
    CHECK(fake::sent.empty());
    enter(102);
    CHECK(mia->room == room);

    // Saved with the room: rights and bans.
    room->rights = {leo->id};
    room->bans = {{mia->id, "mia", 123}};
    const std::string json = hotel::persist::room_to_json(g_hotel, *room);
    hotel::Room copy;
    CHECK(hotel::persist::room_from_json(g_hotel, json, copy) && copy.rights == room->rights && copy.bans.size() == 1 &&
          copy.bans[0].username == "mia" && copy.bans[0].end_s == 123);
    room->bans.clear();

    hotel::eject_all(g_hotel, *room);
    while (!g_hotel.rooms.all().empty()) g_hotel.rooms.remove(g_hotel.rooms.all().front().id);
    end({100, 101, 102});
}

// The room's word filter: matches in any case become bobba, in one pass. A filter of one-letter words, each case its own word in
// Arcturus, grew the line fivefold a word until the hotel ran out of memory; here a line grows at most fivefold in all.
void word_filter() {
    hotel::Room room;
    hotel::User speaker;
    room.word_filter = {"darn", "darned", "x"};
    std::string line = "Darned! darn it, X";
    hotel::filter_room_chat(room, speaker, line);
    CHECK(line == "bobba! bobba it, bobba");  // the longest word where several match
    room.word_filter.clear();
    for (const char ch : std::string("bBoOaA")) room.word_filter.emplace_back(1, ch);
    line = std::string(100, 'b');
    hotel::filter_room_chat(room, speaker, line);
    CHECK(line.size() == 500);
}

}  // namespace

int main() {
    return run_tests({
        {"room_models", room_models},
        {"finding_rooms_by_id", finding_rooms_by_id},
        {"room_items_by_id", room_items_by_id},
        {"room_units_count_users", room_units_count_users},
        {"entering_rooms", entering_rooms},
        {"walking", walking},
        {"room_actions", room_actions},
        {"ignoring", ignoring},
        {"removing_a_user", removing_a_user},
        {"rights_and_bans", rights_and_bans},
        {"word_filter", word_filter},
    });
}
