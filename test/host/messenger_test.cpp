// host_test: link hotel_core
// The messenger: the friend graph, the friend list's packets, requests, changes reaching friends, chat.
#include "helpers.hpp"

namespace {

std::vector<uint8_t> ids_body(std::initializer_list<int32_t> ids, int32_t count = -1) {
    std::vector<uint8_t> b;
    put_i32(b, count < 0 ? int32_t(ids.size()) : count);
    for (int32_t id : ids) put_i32(b, id);
    return b;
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


// alice and dave, whom the tests below need as users who exist and are offline.
void offline_users() {
    begin();
    for (const char* name : {"alice", "dave"}) {
        CHECK(login(98, token_for(name)));
        fake::run_posted();
        end({98});
        const hotel::User* u = g_hotel.users.find_by_username(name);
        CHECK(u && !u->online());
    }
}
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
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    hotel::User* frank = g_hotel.users.find_by_username("frank");
    CHECK(erin && frank);
    if (!erin || !frank) return end({40, 41});

    // No friends: MessengerInit, then one empty page with 0 pages in all, as Arcturus.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 40, request_packet(hotel::packets::in::REQUEST_FRIENDS_INIT)));
    fake::run_posted();
    CHECK(headers_sent_to(40) == (std::vector<uint16_t>{out::MESSENGER_INIT, out::FRIENDS}));
    if (fake::sent.size() == 2) {
        BodyReader init{fake::sent[0].bytes};
        CHECK(init.i32() == hotel::MAXIMUM_FRIENDS && init.i32() == 1337 && init.i32() == hotel::MAXIMUM_FRIENDS_HC);
        CHECK(init.i32() == 0 && init.at_end());  // no categories
        BodyReader friends{fake::sent[1].bytes};
        CHECK(friends.i32() == 0 && friends.i32() == 0 && friends.i32() == 0 && friends.at_end());
    }

    CHECK(g_hotel.friends.befriend(erin->id, frank->id));
    CHECK(g_hotel.friends.set_relation(erin->id, frank->id, hotel::Relation::Smile));
    frank->set_motto("hi");
    frank->set_gender("F");
    for (const bool online : {true, false}) {
        frank->set_online(online);
        fake::run_posted();  // the change goes to Erin as UpdateFriend first (see user_changes_reach_friends)
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, 40, request_packet(hotel::packets::in::REQUEST_FRIENDS_INIT)));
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
    g_hotel.friends.remove_user(erin->id);
    end({40, 41});
}

void get_friend_requests() {
    begin();
    CHECK(hotel::on_open(g_hotel, 42));
    CHECK(hotel::on_message(g_hotel, 42, request_packet(hotel::packets::in::FRIEND_REQUESTS)));  // before login: ignored
    fake::run_posted();
    CHECK(fake::sent.empty() && fake::closed.empty());
    end({42});

    begin();
    CHECK(login(43, token_for("erin")));
    CHECK(login(44, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    hotel::User* frank = g_hotel.users.find_by_username("frank");
    hotel::User* alice = g_hotel.users.find_by_username("alice");
    hotel::User* dave = g_hotel.users.find_by_username("dave");  // from offline_users
    CHECK(erin && frank && alice && dave);
    if (!erin || !frank || !alice || !dave) return end({43, 44});

    const auto requests_sent = [] {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, 43, request_packet(hotel::packets::in::FRIEND_REQUESTS)));
        fake::run_posted();
        CHECK(headers_sent_to(43) == std::vector<uint16_t>{out::LOAD_FRIEND_REQUESTS});
    };
    requests_sent();
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 0 && r.i32() == 0 && r.at_end());
    }

    // Erin got two, oldest first; the one she sent is not hers to answer.
    CHECK(g_hotel.friends.request_friendship(frank->id, erin->id) && g_hotel.friends.request_friendship(alice->id, erin->id));
    CHECK(g_hotel.friends.request_friendship(erin->id, dave->id));
    frank->set_online(false);  // the look is sent anyway, as Arcturus
    requests_sent();
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 2 && r.i32() == 2);
        CHECK(r.i32() == frank->id && r.str() == "frank" && r.str() == frank->look());
        CHECK(r.i32() == alice->id && r.str() == "alice" && r.str() == alice->look() && r.at_end());
    }
    g_hotel.friends.remove_user(erin->id);
    end({43, 44});
}

void user_changes_reach_friends() {
    hotel::FriendGraph& g = g_hotel.friends;
    begin();
    CHECK(login(47, token_for("erin")));
    CHECK(login(48, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    hotel::User* frank = g_hotel.users.find_by_username("frank");
    hotel::User* dave = g_hotel.users.find_by_username("dave");
    CHECK(erin && frank && dave);
    if (!erin || !frank || !dave) return end({47, 48});
    CHECK(g.befriend(erin->id, frank->id) && g.set_relation(erin->id, frank->id, hotel::Relation::Heart));
    fake::sent.clear();

    // A new motto and clothes: nobody is told (Arcturus's Messenger.connectionChanged); friends see them when they next load the list.
    frank->set_motto("changed motto");
    frank->set_look("hd-180-1.ch-210-66");
    fake::run_posted();
    CHECK(fake::sent.empty());

    // Going offline is told, once the event is done: to Erin, once, with Frank as he is now and her own relation to him.
    hotel::on_closed(g_hotel, 48);
    CHECK(fake::sent.empty());  // not before the event is done
    fake::run_posted();
    CHECK(headers_sent_to(47) == std::vector<uint16_t>{out::UPDATE_FRIEND} && fake::sent.size() == 1);
    if (fake::sent.size() == 1) {
        const FriendUpdate u = read_friend_update(fake::sent[0]);
        CHECK(u.action == 0 && u.id == frank->id && !u.online && u.look == "hd-180-1.ch-210-66" && u.motto == "changed motto");
        CHECK(u.relation == 1);  // Heart
    }
    CHECK(login(48, token_for("frank")));
    fake::run_posted();

    // Setting what is already there is no change; nor is a change nobody's friend can see, or one of a user with no friends.
    fake::sent.clear();
    frank->set_motto("changed motto");
    dave->set_motto("dave's motto");
    fake::run_posted();
    CHECK(fake::sent.empty());

    // Logging out tells friends; an offline friend is told nothing; logging in again tells them.
    hotel::on_closed(g_hotel, 47);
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
    hotel::FriendGraph& g = g_hotel.friends;
    begin();
    CHECK(login(50, token_for("erin")));
    CHECK(login(51, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    hotel::User* frank = g_hotel.users.find_by_username("frank");
    hotel::User* dave = g_hotel.users.find_by_username("dave");  // offline
    CHECK(erin && frank && dave && !dave->online());
    if (!erin || !frank || !dave) return end({50, 51});
    const auto send_from = [](int conn, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, conn, packet_with(header, body)));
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
    fake::now_us += core::US_PER_S;  // past the packet's limit (Router::limit)
    send_from(50, in::REQUEST_FRIEND, str_body("frank"));
    CHECK(fake::sent.empty());
    fake::now_us += core::US_PER_S;  // past the packet's limit (Router::limit)
    send_from(50, in::REQUEST_FRIEND, str_body("erin"));
    CHECK(fake::sent.empty());
    fake::now_us += core::US_PER_S;  // past the packet's limit (Router::limit)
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

void accept_and_decline_friend_requests() {
    using hotel::packets::in::ACCEPT_FRIEND_REQUESTS;
    using hotel::packets::in::DECLINE_FRIEND_REQUESTS;
    hotel::FriendGraph& g = g_hotel.friends;
    begin();
    CHECK(login(45, token_for("erin")));
    CHECK(login(46, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    hotel::User* frank = g_hotel.users.find_by_username("frank");
    hotel::User* alice = g_hotel.users.find_by_username("alice");
    hotel::User* dave = g_hotel.users.find_by_username("dave");
    CHECK(erin && frank && alice && dave);
    if (!erin || !frank || !alice || !dave) return end({45, 46});
    frank->set_online(true);  // an earlier test took him offline by hand

    // Frank asked; Erin accepts. Both are told, each about the other; Redis is down, so FriendListSize is left (logged).
    CHECK(g.request_friendship(frank->id, erin->id));
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 45, packet_with(ACCEPT_FRIEND_REQUESTS, ids_body({frank->id}))));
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
    fake::now_us += core::US_PER_S;  // past the packet's limit (Router::limit), as each ACCEPT_FRIEND_REQUESTS below
    CHECK(hotel::on_message(g_hotel, 45, packet_with(ACCEPT_FRIEND_REQUESTS, ids_body({frank->id, dave->id, alice->id, 999}))));
    fake::run_posted();
    CHECK(g.friend_count(erin->id) == 1 && g.has_request(erin->id, alice->id));
    CHECK(headers_sent_to(45) == std::vector<uint16_t>{out::FRIEND_REQUEST_ERROR} && headers_sent_to(46).empty());
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 0 && r.i32() == 4 && r.at_end());  // target not found
    }

    // A 0 stops the list, as Arcturus.
    CHECK(g.request_friendship(dave->id, erin->id));
    fake::now_us += core::US_PER_S;
    CHECK(hotel::on_message(g_hotel, 45, packet_with(ACCEPT_FRIEND_REQUESTS, ids_body({0, dave->id}))));
    fake::run_posted();
    CHECK(!g.are_friends(erin->id, dave->id) && g.has_request(dave->id, erin->id));

    // Declining some: the requests between them go, either way. Declining all: every request to Erin goes, not hers to others.
    std::vector<uint8_t> some = {0};
    for (uint8_t b : ids_body({alice->id})) some.push_back(b);
    CHECK(hotel::on_message(g_hotel, 45, packet_with(DECLINE_FRIEND_REQUESTS, some)));
    fake::run_posted();
    CHECK(!g.has_request(erin->id, alice->id) && g.has_request(dave->id, erin->id));
    CHECK(g.request_friendship(erin->id, alice->id));
    CHECK(hotel::on_message(g_hotel, 45, packet_with(DECLINE_FRIEND_REQUESTS, {1})));
    fake::run_posted();
    CHECK(std::ranges::empty(g.requests_to(erin->id)) && g.has_request(erin->id, alice->id));
    CHECK(fake::closed.empty());

    // A list shorter than its count is malformed: the connection closes.
    CHECK(g.request_friendship(dave->id, erin->id));
    fake::now_us += core::US_PER_S;
    CHECK(!hotel::on_message(g_hotel, 45, packet_with(ACCEPT_FRIEND_REQUESTS, ids_body({dave->id}, 2))));

    // Limits: 200, 500 in Habbo Club, none with acc_infinite_friends.
    const int64_t now_s = fake::now_us / core::US_PER_S;
    CHECK(hotel::max_friends(*dave, now_s) == hotel::MAXIMUM_FRIENDS);
    dave->inventory.club.add(60, now_s);
    CHECK(hotel::max_friends(*dave, now_s) == hotel::MAXIMUM_FRIENDS_HC);
    dave->inventory.club.remove(-1, now_s);
    CHECK(hotel::max_friends(*dave, now_s) == hotel::MAXIMUM_FRIENDS);
    const hotel::Rank* rank = &dave->rank();
    dave->set_rank(hotel::RANKS[6]);  // Administrator
    CHECK(hotel::max_friends(*dave, now_s) == std::numeric_limits<int32_t>::max());
    dave->set_rank(*rank);

    // Requests waiting count as friends to be: with friends and requests at the limit, another is refused, OwnListFull. (Frank:
    // Erin's connection closed above.)
    std::vector<hotel::UserRef> asked;
    CHECK(hotel::max_friends(*frank, now_s) <= hotel::MAXIMUM_FRIENDS_HC);  // not staff, whose list has no end
    while (hotel::max_friends(*frank, now_s) <= hotel::MAXIMUM_FRIENDS_HC &&
           int64_t(g.friend_count(frank->id) + g.requests_from(frank->id)) < hotel::max_friends(*frank, now_s)) {
        hotel::User* u = g_hotel.users.add("asked" + std::to_string(asked.size()));
        asked.push_back(u->ref());
        CHECK(g.request_friendship(frank->id, u->id));
    }
    hotel::User* one_more = g_hotel.users.add("onemore");
    fake::now_us += 1'000'000;  // past the packet's limit (Router::limit)
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 46, packet_with(hotel::packets::in::REQUEST_FRIEND, str_body("onemore"))));
    fake::run_posted();
    CHECK(!g.has_request(frank->id, one_more->id) && headers_sent_to(46) == std::vector<uint16_t>{out::FRIEND_REQUEST_ERROR});
    for (const hotel::UserRef ref : asked) hotel::remove_user(g_hotel, ref);
    hotel::remove_user(g_hotel, one_more->ref());

    g.remove_user(erin->id);
    g.remove_user(alice->id);
    g.remove_user(dave->id);
    end({45, 46});
}

}  // namespace

int main() {
    return run_tests({
        {"offline_users", offline_users},
        {"friend_graph", friend_graph},
        {"request_friends_init", request_friends_init},
        {"get_friend_requests", get_friend_requests},
        {"accept_and_decline_friend_requests", accept_and_decline_friend_requests},
        {"user_changes_reach_friends", user_changes_reach_friends},
        {"messenger_packets", messenger_packets},
    });
}
