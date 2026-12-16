// host_test: link hotel_core
// Connections and login: the login packets, closing on bad input, time-outs, replaced logins, ranks and permissions.
#include <iterator>
#include <utility>

#include "helpers.hpp"
#include "hotel/navigator/state.hpp"

namespace {

bool was_closed(int conn) {
    for (int c : fake::closed)
        if (c == conn) return true;
    return false;
}

std::vector<uint16_t> login_packets(bool first_login) {
    std::vector<uint16_t> v = {out::SECURE_LOGIN_OK, out::USER_HOME_ROOM, out::USER_EFFECTS_LIST, out::USER_CLOTHES};
    v.insert(v.end(), LOGIN_TAIL.begin(), LOGIN_TAIL.end());
    if (first_login) v.push_back(out::NAVIGATOR_SAVED_SEARCHES);
    return v;
}

const std::vector<uint16_t> LOGIN_PACKETS = login_packets(true);

void login_sends_the_login_packets() {
    begin();
    const std::string token = token_for("alice");
    CHECK(login(10, token));
    CHECK(fake::sent.empty());  // queued, not sent yet: sends happen in posted work
    fake::run_posted();
    CHECK(headers_sent_to(10) == LOGIN_PACKETS);
    hotel::User* alice = g_hotel.users.find_by_username("alice");
    CHECK(alice && alice->online() && hotel::connection_of(*alice));
    end({10});
    CHECK(alice && !alice->online());
}

void bad_ticket_closes() {
    begin();
    CHECK(hotel::on_open(g_hotel, 11));
    CHECK(!hotel::on_message(g_hotel, 11, login_packet(std::string(64, 'f'))));
    fake::run_posted();
    CHECK(fake::sent.empty());
    end({11});
}

void malformed_messages_close() {
    begin();
    CHECK(hotel::on_open(g_hotel, 12));
    auto p = login_packet(token_for("bob"));
    p[3] = 99;  // wrong length prefix
    CHECK(!hotel::on_message(g_hotel, 12, p));
    CHECK(!hotel::on_message(g_hotel, 12, std::vector<uint8_t>{0, 0}));  // shorter than a header
    CHECK(!hotel::on_message(g_hotel, 12, std::vector<uint8_t>(hotel::MAX_IN_PACKET + 1, 0)));
    CHECK(!hotel::on_message(g_hotel, 99, login_packet("x")));  // never opened
    end({12});
}

void unknown_packets_are_ignored() {
    begin();
    CHECK(hotel::on_open(g_hotel, 13));
    const std::vector<uint8_t> unknown{0, 0, 0, 4, 0x27, 0x0f, 1, 2};  // header 9999, two body bytes
    CHECK(hotel::on_message(g_hotel, 13, unknown));
    fake::run_posted();
    CHECK(fake::sent.empty() && fake::closed.empty());
    end({13});
}

void silent_connection_times_out() {
    begin();
    CHECK(hotel::on_open(g_hotel, 14));
    hotel::housekeeping(g_hotel, fake::now_us + core::AUTH_TIMEOUT_US - 1);
    CHECK(!was_closed(14));
    hotel::housekeeping(g_hotel, fake::now_us + core::AUTH_TIMEOUT_US);
    CHECK(was_closed(14));
    end({14});
}

void logged_in_connection_does_not_time_out() {
    begin();
    CHECK(login(15, token_for("carol")));
    hotel::housekeeping(g_hotel, fake::now_us + 10 * core::AUTH_TIMEOUT_US);
    CHECK(!was_closed(15));
    end({15});
}

void second_login_replaces_the_first() {
    begin();
    const std::string token = token_for("dave");
    CHECK(login(16, token));
    CHECK(login(17, token));
    CHECK(was_closed(16) && !was_closed(17));
    hotel::User* dave = g_hotel.users.find_by_username("dave");
    CHECK(dave && hotel::connection_of(*dave) && hotel::connection_of(*dave)->fd == 17);
    hotel::on_closed(g_hotel, 16);  // the old socket closes: dave stays online through the new one
    CHECK(dave && dave->online());
    hotel::on_closed(g_hotel, 17);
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
    hotel::on_closed(g_hotel, 19);  // closes before the queued login packets are sent
    CHECK(hotel::on_open(g_hotel, 19));  // and its id is reused right away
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
        CHECK(hotel::on_open(g_hotel, 100 + i));
        conns.push_back(100 + i);
    }
    CHECK(!hotel::on_open(g_hotel, 200));
    for (int c : conns) hotel::on_closed(g_hotel, c);
    CHECK(hotel::on_open(g_hotel, 200));
    end({200});
}

void redis_down_sends_empty_lists() {
    // With clothing owned, UserClothes asks Redis, and so does InventoryAchievements. Redis is not started here, so both queries fail
    // at once, and both are sent empty, in their places: the client still gets every login packet.
    begin();
    const std::string token = token_for("heidi");
    CHECK(login(21, token));
    fake::run_posted();
    hotel::User* heidi = g_hotel.users.find_by_username("heidi");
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
    CHECK(hotel::on_open(g_hotel, 24));
    CHECK(hotel::on_message(g_hotel, 24, request_packet(hotel::packets::in::USER_DATA_REQUEST)));
    fake::run_posted();
    CHECK(fake::sent.empty() && fake::closed.empty());
    end({24});
}

void user_data_request_sends_user_data() {
    begin();
    CHECK(login(25, token_for("alice")));
    fake::run_posted();
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 25, request_packet(hotel::packets::in::USER_DATA_REQUEST)));
    fake::run_posted();
    // As Arcturus's RequestUserDataEvent: the user, their perks and their me-menu settings.
    CHECK((headers_sent_to(25) == std::vector<uint16_t>{out::USER_DATA, out::USER_PERKS, out::ME_MENU_SETTINGS}));
    const hotel::User* alice = g_hotel.users.find_by_username("alice");
    CHECK(alice != nullptr);
    if (fake::sent.size() != 3 || !alice) return end({25});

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

    // Arcturus's perks, in its order: a member has none of the ones a permission gives.
    BodyReader perks{fake::sent[1].bytes};
    const std::pair<const char*, bool> expected[] = {
        {"USE_GUIDE_TOOL", false},      {"GIVE_GUIDE_TOURS", false},         {"JUDGE_CHAT_REVIEWS", false},
        {"VOTE_IN_COMPETITIONS", true}, {"CALL_ON_HELPERS", true},           {"CITIZEN", true},
        {"TRADE", true},                {"HEIGHTMAP_EDITOR_BETA", false},    {"BUILDER_AT_WORK", true},
        {"CALL_ON_HELPERS", true},      {"CAMERA", false},                   {"NAVIGATOR_PHASE_TWO_2014", true},
        {"MOUSE_ZOOM", true},           {"NAVIGATOR_ROOM_THUMBNAIL_CAMERA", true}, {"HABBO_CLUB_OFFER_BETA", true},
    };
    CHECK(perks.i32() == int32_t(std::size(expected)));
    for (const auto& [code, allowed] : expected) {
        CHECK(perks.str() == code);
        perks.str();  // the requirement
        CHECK(perks.boolean() == allowed);
    }
    CHECK(perks.at_end());

    // users_settings' defaults: volumes, old chat, room invites, camera follow, UI flags, chat colour.
    BodyReader settings{fake::sent[2].bytes};
    CHECK(settings.i32() == 100 && settings.i32() == 100 && settings.i32() == 100);
    CHECK(!settings.boolean() && !settings.boolean() && !settings.boolean());
    CHECK(settings.i32() == 1 && settings.i32() == 0 && settings.at_end());

    // Asked again, the same user with the same id.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 25, request_packet(hotel::packets::in::USER_DATA_REQUEST)));
    fake::run_posted();
    CHECK(fake::sent.size() == 3 && BodyReader{fake::sent[0].bytes}.i32() == alice->id);
    end({25});
}

void user_ids_differ() {
    begin();
    CHECK(login(26, token_for("carol")));
    CHECK(login(27, token_for("dave")));
    const hotel::User* carol = g_hotel.users.find_by_username("carol");
    const hotel::User* dave = g_hotel.users.find_by_username("dave");
    CHECK(carol && dave && carol->id > 0 && dave->id > 0 && carol->id != dave->id);
    end({26, 27});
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
                CHECK(r.i32() == INT32_MAX && r.i32() == 0 && r.i32() == 100 && r.i32() == INT32_MAX && r.at_end());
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
    hotel::User* alice = g_hotel.users.find_by_username("alice");
    CHECK(alice != nullptr);
    if (!alice) return;
    navigator_of(*alice).got_default_saved_searches = false;
    navigator_of(*alice).saved_searches.clear();
    // The ids are the hotel's, as Arcturus's users_saved_searches: they go on from where it is.
    g_hotel.next_saved_search_id = 40;
    CHECK(login(32, token_for("alice")));
    fake::run_posted();
    CHECK(headers_sent_to(32) == login_packets(true));
    for (const fake::Sent& sent : fake::sent) {
        if (header_of(sent) != out::NAVIGATOR_SAVED_SEARCHES) continue;
        BodyReader r{sent.bytes};
        CHECK(r.i32() == 3);
        for (auto [id, code] : {std::pair{40, "official-root"}, std::pair{41, "my"}, std::pair{42, "favorites"}})
            CHECK(r.i32() == id && r.str() == code && r.str().empty() && r.str().empty());
        CHECK(r.at_end());
    }
    const auto& searches = navigator_of(*alice).saved_searches;
    CHECK(searches.size() == 3 && searches[1].id == 41 && searches[1].code == "my");
    CHECK(g_hotel.next_saved_search_id == 43);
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
    const hotel::User* alice = g_hotel.users.find_by_username("alice");
    CHECK(alice && &alice->rank() == &hotel::DEFAULT_RANK && alice->rank().name == "Member");
    CHECK((permissions_sent_to(28) == Permissions{0, 1, false}));
    end({28});
}

void permissions_follow_the_rank() {
    begin();
    hotel::User* carol = g_hotel.users.find_by_username("carol");  // logged in by an earlier test
    CHECK(carol != nullptr);
    if (!carol) return;
    carol->set_rank(*hotel::find_rank(7));
    CHECK(login(29, token_for("carol")));
    fake::run_posted();
    CHECK((permissions_sent_to(29) == Permissions{0, 7, true}));
    carol->set_rank(hotel::DEFAULT_RANK);
    end({29});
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

// ---- the router (hotel/protocol/router.hpp) ----

int g_handled = 0;
bool counts(hotel::Hotel&, hotel::Connection&, hotel::Reader&) { return ++g_handled, true; }
bool refuses(hotel::Hotel&, hotel::Connection&, hotel::Reader&) { return ++g_handled, false; }

void router_dispatches_by_header() {
    hotel::Router router;
    CHECK(router.add(500, counts) && router.add(10, refuses, hotel::Router::Needs::nothing) && router.add(700, counts));
    CHECK(!router.add(500, refuses) && router.refused() == 1);  // one handler a packet: the first kept
    CHECK(router.size() == 3 && router.handles(10) && router.handles(500) && router.handles(700) && !router.handles(11));

    hotel::Connection c;
    const std::vector<uint8_t> body;
    const auto dispatch = [&](uint16_t header) {
        hotel::Reader r{body};
        return router.dispatch(g_hotel, c, header, r);
    };
    g_handled = 0;
    CHECK(dispatch(11) && g_handled == 0);   // nobody's: ignored
    CHECK(dispatch(500) && g_handled == 0);  // needs a login: ignored before it
    CHECK(!dispatch(10) && g_handled == 1);  // needs nothing: handled, and its answer is the router's
    hotel::User u;
    c.authed = true;
    c.user = &u;
    CHECK(dispatch(500) && dispatch(700) && g_handled == 3);
    CHECK(!dispatch(10) && g_handled == 4);
}

void every_packet_has_one_handler() {
    // The modules' route tables, from the Hotel constructor: no packet claimed twice.
    namespace in = hotel::packets::in;
    CHECK(g_hotel.router.refused() == 0);
    CHECK(g_hotel.router.handles(in::SECURE_LOGIN) && g_hotel.router.handles(in::ROOM_ENTER) &&
          g_hotel.router.handles(in::CATALOG_BUY_ITEM) && g_hotel.router.handles(in::NAVIGATOR_SEARCH));
}

// ---- logging in and out, as events ----

int g_logging_in = 0, g_logged_in = 0, g_logged_out = 0;

void login_and_logout_are_events() {
    static bool listening = false;
    if (!listening) {
        listening = true;
        g_hotel.events.listen<hotel::UserLoggingIn>([](hotel::Hotel&, const hotel::UserLoggingIn& e) {
            g_logging_in++;
            CHECK(!e.user.connection || e.user.connection->closing);  // not linked to the new login yet
        });
        g_hotel.events.listen<hotel::UserLoggedIn>([](hotel::Hotel&, const hotel::UserLoggedIn& e) {
            g_logged_in++;
            CHECK(e.user.online() && hotel::connection_of(e.user));
        });
        g_hotel.events.listen<hotel::UserLoggedOut>([](hotel::Hotel&, const hotel::UserLoggedOut& e) {
            g_logged_out++;
            CHECK(!e.user.online() && !e.user.connection);
        });
    }
    begin();
    g_logging_in = g_logged_in = g_logged_out = 0;
    const std::string token = token_for("lou");
    CHECK(login(30, token) && g_logging_in == 1 && g_logged_in == 1);
    CHECK(login(31, token) && g_logging_in == 2 && g_logged_in == 2);  // replaces the first
    hotel::on_closed(g_hotel, 30);
    CHECK(g_logged_out == 0);  // replaced: still online through the second
    hotel::on_closed(g_hotel, 31);
    CHECK(g_logged_out == 1);
    end({});
}

}  // namespace

int main() {
    return run_tests({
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
        {"rank_table", rank_table},
        {"access_values", access_values},
        {"router_dispatches_by_header", router_dispatches_by_header},
        {"every_packet_has_one_handler", every_packet_has_one_handler},
        {"login_and_logout_are_events", login_and_logout_are_events},
    });
}
