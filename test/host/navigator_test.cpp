// host_test: link hotel_core
// The navigator: room categories, the window's settings and saved searches, rooms and searching them.
#include "helpers.hpp"
#include "hotel/navigator/state.hpp"

namespace {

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

std::vector<int32_t> ids_of(const ResultList& l) {
    std::vector<int32_t> ids;
    for (const ListedRoom& r : l.rooms) ids.push_back(r.id);
    return ids;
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
    CHECK(hotel::on_open(g_hotel, 53));
    CHECK(hotel::on_message(g_hotel, 53, request_packet(in::REQUEST_NAVIGATOR_INIT)));  // before login: ignored
    fake::run_posted();
    CHECK(fake::sent.empty());
    end({53});

    begin();
    CHECK(login(54, token_for("erin")));
    fake::run_posted();
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    CHECK(erin != nullptr);
    if (!erin) return end({54});
    const auto send_from = [](uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, 54, packet_with(header, body)));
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
    const auto& lists = navigator_of(*erin).lists;
    CHECK(fake::sent.empty() && lists.size() == 2);
    if (lists.size() == 2) {
        CHECK(lists[0].code == "popular" && lists[0].collapsed && lists[0].thumbnails);
        CHECK(lists[1].code == "history" && !lists[1].collapsed);
    }

    // Saved searches: added with the next id, cut at 255 characters (not bytes), deleted by id.
    const auto& searches = navigator_of(*erin).saved_searches;
    const size_t before = searches.size();
    std::vector<uint8_t> add = str_body("hotel_view");
    std::string filter;
    for (int i = 0; i < 130; i++) filter += "\xC3\xA9";  // 130 two-byte characters, then 140 one-byte: 270 characters, 400 bytes
    filter += std::string(140, 'a');
    put_str(add, filter);
    send_from(in::NAVIGATOR_SAVED_SEARCH_ADD, add);
    CHECK(headers_sent_to(54) == std::vector<uint16_t>{out::NAVIGATOR_SAVED_SEARCHES});
    CHECK(searches.size() == before + 1);
    if (searches.size() == before + 1) {
        const hotel::SavedSearch added = searches.back();
        CHECK(added.code == "hotel_view" && added.filter.size() == 130 * 2 + 125 && added.id == int32_t(before) + 1);
        std::vector<uint8_t> del;
        put_i32(del, added.id);
        send_from(in::NAVIGATOR_SAVED_SEARCH_DELETE, del);
        CHECK(headers_sent_to(54) == std::vector<uint16_t>{out::NAVIGATOR_SAVED_SEARCHES} && searches.size() == before);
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
    send_from(in::GET_USER_EVENT_CATS, {});  // read as Arcturus reads it: the navigator's settings
    CHECK(headers_sent_to(54) == std::vector<uint16_t>{out::NEW_NAVIGATOR_SETTINGS});

    navigator_of(*erin).lists.clear();
    navigator_of(*erin).window = {};
    end({54});
}

void rooms_and_navigator_search() {
    namespace in = hotel::packets::in;
    hotel::RoomStore& rooms = g_hotel.rooms;
    CHECK(rooms.all().empty());
    begin();
    CHECK(login(60, token_for("erin")));
    CHECK(login(61, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    hotel::User* frank = g_hotel.users.find_by_username("frank");
    CHECK(erin && frank);
    if (!erin || !frank) return end({60, 61});
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        fake::now_us += core::US_PER_S;  // each packet a new try: past any packet's limit (Router::limit)
        CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
        fake::run_posted();
    };
    const auto search = [&](int fd, std::string_view view, std::string_view query) {
        send_from(fd, in::NAVIGATOR_SEARCH, search_body(view, query));
        CHECK(headers_sent_to(fd) == std::vector<uint16_t>{out::NEW_NAVIGATOR_SEARCH_RESULTS});
        return fake::sent.size() == 1 ? read_search_results(fake::sent[0].bytes, view, query) : std::vector<ResultList>{};
    };

    // The store: ids from 1, never reused.
    hotel::Room* a = rooms.create(erin->id, erin->username(), "Erin's place", "A cosy room", "model_a", 1, 25, 0);
    hotel::Room* b = rooms.create(frank->id, frank->username(), "Frank's Disco", "Dance!", "model_b", 2, 50, 2);
    CHECK(a && b && a->id == 1 && b->id == 2);
    if (!a || !b) return end({60, 61});
    b->tags = {"disco", "music"};
    hotel::Room* c = rooms.create(erin->id, erin->username(), "Secret", "", "model_c", 1, 10, 0);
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
    navigator_of(*erin).favorite_rooms = {2, 99};  // 99 does not exist
    navigator_of(*erin).lists.push_back({"favorites", true, true});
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
        CHECK(!hotel::on_message(g_hotel, 60, packet_with(in::CREATE_ROOM, body)));
    }

    // DeleteRoom: only the owner's own, never their home room.
    send_from(61, in::DELETE_ROOM, i32_body(1));  // erin's
    CHECK(rooms.find(1));
    erin->set_home_room(1);
    send_from(60, in::DELETE_ROOM, i32_body(1));
    CHECK(rooms.find(1));
    erin->set_home_room(0);
    send_from(60, in::DELETE_ROOM, i32_body(1));
    CHECK(!rooms.find(1) && rooms.all().size() == 2);
    send_from(60, in::DELETE_ROOM, i32_body(42));  // none such: ignored
    hotel::Room* d = rooms.create(erin->id, erin->username(), "Again", "", "model_a", 1, 25, 0);
    CHECK(d && d->id == 4);  // ids are not reused

    // The store's limit.
    while (rooms.all().size() < core::MAX_ROOMS) CHECK(rooms.create(frank->id, frank->username(), "Filler", "", "model_a", 1, 25, 0) != nullptr);
    CHECK(!rooms.create(frank->id, frank->username(), "One too many", "", "model_a", 1, 25, 0));

    while (!rooms.all().empty()) rooms.remove(rooms.all().front().id);
    navigator_of(*erin).favorite_rooms.clear();
    navigator_of(*erin).lists.clear();
    end({60, 61});
}

}  // namespace

int main() {
    return run_tests({
        {"room_categories_from_redis", room_categories_from_redis},
        {"navigator_window", navigator_window},
        {"rooms_and_navigator_search", rooms_and_navigator_search},
    });
}
