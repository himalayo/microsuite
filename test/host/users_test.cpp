// host_test: link hotel_core
// The user's club, credits, achievements, client settings, profile, relationships, new-user tour and name changes.
#include <algorithm>
#include <string>
#include <vector>

#include "core/accounts.hpp"
#include "helpers.hpp"

namespace {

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

// UserStore's name index: an exact name finds its user, a name in any case is taken, a prefix finds every user it starts, and a
// rename or a removal moves or drops the user in it.
void names_by_index() {
    hotel::UserStore store;
    hotel::User* ann = store.add("Ann");
    hotel::User* anna = store.add("anna");
    hotel::User* bob = store.add("Bob");
    CHECK(ann && anna && bob);
    if (!ann || !anna || !bob) return;
    CHECK(store.find_by_username("Ann") == ann && store.find_by_username("anna") == anna && !store.find_by_username("ann"));
    CHECK(!store.name_available("ANN") && !store.name_available("Anna") && store.name_available("Annie"));
    CHECK(store.name_available("ANN", ann));  // their own, in another case
    CHECK(store.restore(10, "ANN") != nullptr);  // a saved user is restored whatever the case of others'
    CHECK(!store.name_available("ann", ann));    // now taken by them too
    const auto names = [&store](std::string_view prefix) {
        std::vector<std::string> out;
        for (const hotel::User* u : store.with_name_prefix(prefix)) out.emplace_back(u->username());
        std::ranges::sort(out);
        return out;
    };
    CHECK((names("an") == std::vector<std::string>{"ANN", "Ann", "anna"}) && (names("b") == std::vector<std::string>{"Bob"}));
    CHECK(names("c").empty() && names("annaa").empty() && names("").size() == 4);
    CHECK(store.rename(*bob, "Carl") == hotel::UserStore::Renamed::ok);
    CHECK(!store.find_by_username("Bob") && store.find_by_username("Carl") == bob && store.name_available("bob"));
    CHECK(names("b").empty() && (names("c") == std::vector<std::string>{"Carl"}));
    CHECK(store.remove(anna->ref()));
    CHECK(!store.find_by_username("anna") && store.name_available("Anna") && (names("an") == std::vector<std::string>{"ANN", "Ann"}));
}

void club_period_arithmetic() {
    hotel::User u;
    hotel::inventory::ClubComponent& club = u.inventory.club;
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
    CHECK(login(34, token_for("dave")));
    fake::run_posted();
    hotel::User* dave = g_hotel.users.find_by_username("dave");
    CHECK(dave != nullptr);
    if (!dave) return end({34});
    fake::sent.clear();
    const int64_t now_s = fake::now_us / core::US_PER_S;
    hotel::add_club(g_hotel, *dave, 2 * 86400 + 30, now_s);  // what RCON's modifysubscription does
    fake::run_posted();
    CHECK(headers_sent_to(34) == (std::vector<uint16_t>{out::USER_CLUB, out::USER_PERMISSIONS}));
    // Minutes round up; at 7 days left or fewer, the normal response says the discount is there (3)
    CHECK((club_sent_to(34) == Club{2, 3, false, 0, 2 * 24 * 60 + 1}));
    CHECK((permissions_sent_to(34) == Permissions{2, 1, false}));

    // Expiry, from housekeeping: one more second than the period has
    fake::sent.clear();
    fake::now_us += (2 * 86400 + 30) * core::US_PER_S;
    hotel::housekeeping(g_hotel, fake::now_us);
    fake::run_posted();
    CHECK(headers_sent_to(34) == (std::vector<uint16_t>{out::USER_CLUB, out::USER_PERMISSIONS}));
    CHECK((club_sent_to(34) == Club{0, 0, true, 2, 0}));
    CHECK((permissions_sent_to(34) == Permissions{0, 1, false}));
    fake::sent.clear();
    hotel::housekeeping(g_hotel, fake::now_us);  // only once
    fake::run_posted();
    CHECK(headers_sent_to(34).empty());
    end({34});

    // Under a day left still counts as one day, and has the discount too (the login's response type, 1, otherwise)
    begin();
    dave->inventory.club.add(90, fake::now_us / core::US_PER_S);
    CHECK(login(35, token_for("dave")));
    fake::run_posted();
    CHECK((club_sent_to(35) == Club{1, 3, true, 2, 2}));
    CHECK((permissions_sent_to(35) == Permissions{2, 1, false}));
    dave->inventory.club.remove(-1, fake::now_us / core::US_PER_S);
    end({35});

    // More than 7 days left: the login's own response type
    begin();
    dave->inventory.club.add(8 * 86400, fake::now_us / core::US_PER_S);
    CHECK(login(36, token_for("dave")));
    fake::run_posted();
    CHECK(club_sent_to(36).days == 8 && club_sent_to(36).response == 1);
    dave->inventory.club.remove(-1, fake::now_us / core::US_PER_S);
    end({36});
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

// AchievementList for one achievement, three levels, at several progresses, against what Arcturus's AchievementListComposer sends.
void achievement_list_follows_progress() {
    const hotel::Achievement ach{.id = 7, .name = "Login", .category = "identity", .levels = "1:5:10:0:10,2:8:20:0:20,3:15:30:4:30"};
    auto entry_at = [&](int32_t progress) {
        hotel::User u;
        if (progress >= 0) u.set_achievement_progress(7, progress);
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
    hotel::User* dave = g_hotel.users.find_by_username("dave");
    CHECK(dave != nullptr);
    if (!dave) return;
    CHECK(login(38, token_for("dave")));
    fake::run_posted();
    const hotel::Achievement ach{.id = 40, .name = "Chef", .category = "games", .levels = "1:2:10:0:5,2:5:20:105:15,3:9:0:0:25"};
    const int32_t score = dave->achievement_score();
    auto step = [&](int32_t amount, hotel::Progressed expected, std::vector<uint16_t> packets) {
        fake::sent.clear();
        CHECK(hotel::progress_achievement(g_hotel, *dave, ach, amount) == expected);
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
    CHECK(dave->achievement_score() == score + 5 && dave->currency(0) == 10);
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
            // A new badge is told with id 0, as Arcturus, which has not saved it yet.
            case out::ADD_USER_BADGE: CHECK(r.i32() == 0 && r.str() == "ACH_Chef1" && r.at_end()); break;
            case out::ADD_HABBO_ITEM: CHECK(r.i32() == 1 && r.i32() == 4 && r.i32() == 1 && r.i32() == 0 && r.at_end()); break;
            case out::USER_POINTS: CHECK(r.i32() == 10 && r.i32() == 10 && r.i32() == 0 && r.at_end()); break;
            default: break;
        }
    }
    // 5: level 2. The same badge renamed (no AddUserBadge), 20 of currency 105
    step(3, P::LevelUp, {out::ACHIEVEMENT_PROGRESS, out::ACHIEVEMENT_UNLOCKED, out::ADD_HABBO_ITEM, out::USER_POINTS});
    CHECK(dave->inventory.badges.find("ACH_Chef1") == nullptr && dave->inventory.badges.find("ACH_Chef2") &&
          dave->inventory.badges.find("ACH_Chef2")->id == badge_id && dave->inventory.badges.badges().size() == 1);
    CHECK(dave->achievement_score() == score + 20 && dave->currency(105) == 20 && dave->currency(0) == 10);
    for (const fake::Sent& s : fake::sent) {
        BodyReader r{s.bytes};
        if (header_of(s) == out::ACHIEVEMENT_UNLOCKED)
            CHECK(r.i32() == 40 && r.i32() == 2 && r.i32() == 144 && r.str() == "ACH_Chef2" && r.i32() == 20 && r.i32() == 105 &&
                  r.i32() == 0 && r.i32() == 10 && r.i32() == 21 && r.str() == "ACH_Chef1");
        if (header_of(s) == out::ADD_HABBO_ITEM)  // a badge renamed has its id
            CHECK(r.i32() == 1 && r.i32() == 4 && r.i32() == 1 && r.i32() == badge_id && r.at_end());
    }
    // Past the last level in one go (5 + 10): level 3, no reward (amount 0), so no UserPoints
    step(10, P::LevelUp, {out::ACHIEVEMENT_PROGRESS, out::ACHIEVEMENT_UNLOCKED, out::ADD_HABBO_ITEM});
    CHECK(dave->achievement_score() == score + 45 && dave->achievement_progress(40) == 15);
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
    hotel::User* dave = g_hotel.users.find_by_username("dave");
    CHECK(dave != nullptr);
    if (!dave) return end({39});
    dave->add_currency(5, 7);
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 39, request_packet(hotel::packets::in::REQUEST_CREDITS)));
    fake::run_posted();
    CHECK(headers_sent_to(39) == (std::vector<uint16_t>{out::USER_CREDITS, out::USER_CURRENCY}));
    if (fake::sent.size() == 2) {
        BodyReader credits{fake::sent[0].bytes};
        CHECK(credits.str() == std::to_string(dave->credits()) + ".0" && credits.at_end());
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
    CHECK(hotel::on_open(g_hotel, 36));
    CHECK(hotel::on_message(g_hotel, 36, request_packet(hotel::packets::in::REQUEST_ACHIEVEMENTS)));  // before login: ignored
    fake::run_posted();
    CHECK(fake::sent.empty() && fake::closed.empty());
    end({36});

    // Redis is not started here: the list is sent empty, with its default category
    begin();
    CHECK(login(37, token_for("alice")));
    fake::run_posted();
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 37, request_packet(hotel::packets::in::REQUEST_ACHIEVEMENTS)));
    fake::run_posted();
    CHECK(headers_sent_to(37) == std::vector<uint16_t>{out::ACHIEVEMENT_LIST});
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 0 && r.str().empty() && r.at_end());
    }
    end({37});
}

void client_settings() {
    namespace in = hotel::packets::in;
    begin();
    CHECK(login(38, token_for("dave")));
    fake::run_posted();
    hotel::User* dave = g_hotel.users.find_by_username("dave");
    CHECK(dave != nullptr);
    if (!dave) return end({38});
    const auto send = [](uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, 38, packet_with(header, body)));
        fake::run_posted();
    };
    const auto settings = [&] {
        send(in::GET_SOUND_SETTINGS, {});
        CHECK(headers_sent_to(38) == std::vector<uint16_t>{out::ME_MENU_SETTINGS});
        std::vector<int32_t> v;
        if (fake::sent.size() == 1) {
            BodyReader r{fake::sent[0].bytes};
            v = {r.i32(), r.i32(), r.i32(), r.boolean(), r.boolean(), r.boolean(), r.i32(), r.i32()};
            CHECK(r.at_end());
        }
        return v;
    };
    CHECK(settings() == (std::vector<int32_t>{100, 100, 100, 0, 0, 0, 1, 0}));  // the defaults

    std::vector<uint8_t> v = i32_body(10);
    put_i32(v, 250);  // kept within 100
    put_i32(v, -3);
    send(in::SAVE_VOLUMES, v);
    send(in::SAVE_OLD_CHAT, {1});
    send(in::SAVE_BLOCK_ROOM_INVITES, {1});
    send(in::SAVE_BLOCK_CAMERA_FOLLOW, {1});
    send(in::SAVE_BLOCK_CAMERA_FOLLOW, {0});
    send(in::SAVE_UI_FLAGS, i32_body(9));
    send(in::SAVE_CHAT_BUBBLE, i32_body(5));
    CHECK(fake::sent.empty());  // nothing said back
    CHECK(settings() == (std::vector<int32_t>{10, 100, 0, 1, 1, 0, 9, 5}));

    send(in::SAVE_CHAT_BUBBLE, i32_body(23));  // a staff bubble: not for a member
    CHECK(dave->settings.chat_color == 5);
    send(in::SAVE_CHAT_BUBBLE, i32_body(999));  // unknown: the normal one
    CHECK(dave->settings.chat_color == 0);
    dave->set_rank(*hotel::find_rank(7));
    send(in::SAVE_CHAT_BUBBLE, i32_body(23));
    CHECK(dave->settings.chat_color == 23);
    dave->set_rank(hotel::DEFAULT_RANK);

    // Cut short: the connection is closed.
    fake::sent.clear();
    CHECK(!hotel::on_message(g_hotel, 38, packet_with(in::SAVE_VOLUMES, i32_body(1))));
    end({38});
}

void profile_and_relationships() {
    namespace in = hotel::packets::in;
    using hotel::Relation;
    begin();
    CHECK(login(34, token_for("kim")));
    fake::run_posted();
    hotel::User* kim = g_hotel.users.find_by_username("kim");
    hotel::User* lou = g_hotel.users.add("lou");
    hotel::User* max = g_hotel.users.add("max");
    hotel::User* ned = g_hotel.users.add("ned");
    CHECK(kim && lou && max && ned);
    if (!kim || !lou || !max || !ned) return end({34});
    hotel::FriendGraph& friends = g_hotel.friends;
    for (hotel::User* f : {kim, max, ned}) CHECK(friends.befriend(lou->id, f->id));
    CHECK(friends.set_relation(lou->id, max->id, Relation::Heart) && friends.set_relation(lou->id, ned->id, Relation::Heart) &&
          friends.set_relation(lou->id, kim->id, Relation::Bobba));
    CHECK(friends.set_relation(max->id, lou->id, Relation::Smile));  // max's choice, not lou's
    lou->set_motto("hello");
    lou->set_achievement_score(120);
    lou->created_s = 0;
    lou->last_online_s = fake::now_us / core::US_PER_S - 90;
    fake::run_posted();  // the friend list updates for kim
    const auto ask = [](uint16_t header, int32_t id) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, 34, packet_with(header, i32_body(id))));
        fake::run_posted();
    };

    ask(in::GET_USER_PROFILE, lou->id);
    CHECK(headers_sent_to(34) == std::vector<uint16_t>{out::USER_PROFILE});
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == lou->id && r.str() == "lou" && r.str() == lou->look() && r.str() == "hello");
        const std::string date = r.str();
        CHECK(date.size() == 10 && date[2] == '-' && date[5] == '-');  // dd-MM-yyyy
        CHECK(r.i32() == 120 && r.i32() == 3);                          // score, friends
        CHECK(r.boolean() && !r.boolean() && !r.boolean());             // kim's friend, no request, offline
        CHECK(r.i32() == 0 && r.i32() == 90 && r.boolean() && r.at_end());
    }
    ask(in::GET_USER_PROFILE, 999999);  // nobody
    CHECK(fake::sent.empty());

    ask(in::GET_RELATIONSHIPS, lou->id);
    CHECK(headers_sent_to(34) == std::vector<uint16_t>{out::RELATIONSHIPS});
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == lou->id && r.i32() == 2);
        CHECK(r.i32() == 1 && r.i32() == 2 && r.i32() == max->id && r.str() == "max" && r.str() == max->look());  // hearts
        CHECK(r.i32() == 3 && r.i32() == 1 && r.i32() == kim->id && r.str() == "kim" && r.str() == kim->look());  // bobbas
        CHECK(r.at_end());
    }
    ask(in::GET_RELATIONSHIPS, ned->id);  // ned picked none
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == ned->id && r.i32() == 0 && r.at_end());
    }
    for (hotel::User* f : {kim, max, ned}) friends.unfriend(lou->id, f->id);
    end({34});
}

void new_user_tour() {
    namespace in = hotel::packets::in;
    begin();
    CHECK(login(33, token_for("olga")));
    fake::run_posted();
    hotel::User* olga = g_hotel.users.find_by_username("olga");
    CHECK(olga && !olga->nux);
    if (!olga) return end({33});
    const auto proceed = [] {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, 33, request_packet(in::TOUR_PROCEED)));
        fake::run_posted();
        std::string link;
        if (const fake::Sent* s = fake::sent.empty() ? nullptr : &fake::sent[0]) {
            CHECK(fake::sent.size() == 1 && header_of(*s) == out::IN_CLIENT_LINK);
            BodyReader r{s->bytes};
            link = r.str();
            CHECK(r.at_end());
        }
        return link;
    };
    CHECK(proceed() == "helpBubble/add/BOTTOM_BAR_RECEPTION/This is the reception button, it will take you to the hotelview.");
    CHECK(olga->nux);
    CHECK(proceed() == "helpBubble/add/BOTTOM_BAR_NAVIGATOR/This is the navigator button, from here you can visit other rooms.");
    for (int i = 3; i < 11; i++) CHECK(proceed().starts_with("helpBubble/add/"));
    CHECK(proceed() == "helpBubble/add/BOTTOM_BAR_NAVIGATOR/Lets have some fun and start exploring the hotel!");
    CHECK(proceed().empty());  // the tour begun this login: no lobby offer

    // Logged in again: from the first step, and the lobby offer at the end.
    hotel::on_closed(g_hotel, 33);
    fake::run_posted();
    CHECK(login(33, token_for("olga")));
    fake::run_posted();
    CHECK(proceed().starts_with("helpBubble/add/BOTTOM_BAR_RECEPTION/"));
    for (int i = 2; i <= 11; i++) proceed();
    CHECK(proceed() == "nux/lobbyoffer/show");
    end({33});
}

void changing_one_s_name() {
    namespace in = hotel::packets::in;
    using Result = hotel::NameCheckResultComposer::Result;
    CHECK(core::g_accounts.add("pia", "pia password") == core::AccountStore::Added::ok);
    CHECK(core::g_accounts.add("quin", "quin password") == core::AccountStore::Added::ok);
    CHECK(core::g_accounts.add("taken1", "an account") == core::AccountStore::Added::ok);  // no user yet: the name is still taken
    begin();
    const std::string pia_token = token_for("pia");
    CHECK(login(31, pia_token));
    CHECK(login(32, token_for("quin")));
    CHECK(login(30, token_for("rex")));  // a user with no account
    fake::run_posted();
    hotel::User* pia = g_hotel.users.find_by_username("pia");
    hotel::User* quin = g_hotel.users.find_by_username("quin");
    hotel::User* rex = g_hotel.users.find_by_username("rex");
    CHECK(pia && quin && rex);
    if (!pia || !quin || !rex) return end({30, 31, 32});
    CHECK(g_hotel.friends.befriend(pia->id, quin->id));
    hotel::Room* room = g_hotel.rooms.create(pia->id, pia->username(), "Pia's", "", "model_a", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({30, 31, 32});
    room->bans.push_back({pia->id, "pia", fake::now_us / core::US_PER_S + 3600});
    fake::run_posted();
    const auto send = [](int fd, uint16_t header, std::string_view name) {
        fake::sent.clear();
        std::vector<uint8_t> b;
        put_str(b, name);
        CHECK(hotel::on_message(g_hotel, fd, packet_with(header, b)));
        fake::run_posted();
    };
    struct Check {
        int32_t result = -1;
        std::string name;
        std::vector<std::string> suggestions;
    };
    const auto check = [&](int fd, std::string_view name) {
        send(fd, in::CHECK_NAME, name);
        Check out;
        if (const fake::Sent* s = sent_with(fd, out::NAME_CHECK_RESULT)) {
            BodyReader r{s->bytes};
            out.result = r.i32();
            out.name = r.str();
            for (int32_t n = r.i32(); n > 0 && r.ok; n--) out.suggestions.push_back(r.str());
            CHECK(r.at_end());
        }
        return out;
    };

    CHECK(check(31, "pia2").result == -1);  // not allowed to change it: nothing
    pia->set_allow_name_change(true);
    rex->set_allow_name_change(true);
    CHECK(check(31, "pi").result == Result::TOO_SHORT);
    CHECK(check(31, "pia_is_far_too_long").result == Result::TOO_LONG);
    CHECK(check(31, "pia pia").result == Result::NOT_VALID);
    CHECK(check(31, "PIA").result == Result::TAKEN);  // her own
    const Check q = check(31, "Quin");
    CHECK(q.result == Result::TAKEN && q.name == "Quin" && q.suggestions.size() == 4);
    for (const std::string& s : q.suggestions) CHECK(s.starts_with("Quin") && g_hotel.users.name_available(s));
    CHECK(check(31, "TAKEN1").result == Result::TAKEN);  // an account's
    CHECK(check(30, "rexy").result == Result::TAKEN);    // rex's login could not follow him

    // Only the name just checked is taken.
    CHECK(check(31, "Piadora").result == Result::AVAILABLE && pia->name_checked == "Piadora");
    send(31, in::CHANGE_NAME, "Pianist");
    CHECK(fake::sent.empty() && pia->username() == "pia");
    send(31, in::CHANGE_NAME, "Piadora");
    CHECK(pia->username() == "Piadora" && !pia->allow_name_change());
    CHECK(headers_sent_to(31) == (std::vector<uint16_t>{out::ROOM_USER_NAME_CHANGED, out::NAME_CHANGED, out::USER_DATA}));
    if (const fake::Sent* s = sent_with(31, out::NAME_CHANGED)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 0 && r.str() == "Piadora" && r.i32() == 0 && r.at_end());
    }
    CHECK(sent_with(32, out::UPDATE_FRIEND) != nullptr);  // her friend sees it
    // Who she is follows her: the user store, her account, her session, her room and its bans.
    CHECK(g_hotel.users.find_by_username("Piadora") == pia && !g_hotel.users.find_by_username("pia"));
    CHECK(core::g_accounts.check("piadora", "pia password") && !core::g_accounts.find("pia"));
    CHECK(room->owner_name == "Piadora" && room->bans.back().username == "Piadora");
    CHECK(g_hotel.users.name_available("pia"));  // her old name is free again
    hotel::on_closed(g_hotel, 31);
    fake::run_posted();
    CHECK(login(31, pia_token));  // the same token, the same user
    fake::run_posted();
    CHECK(g_hotel.users.find_by_username("Piadora") == pia && pia->online() && !g_hotel.users.find_by_username("pia"));
    CHECK(check(31, "Piadora2").result == -1);  // changed once: no more

    // Allowed again, keeping her own name in another case ends the change; renaming in case only is hers to do.
    pia->set_allow_name_change(true);
    send(31, in::CHANGE_NAME, "PIADORA");
    CHECK(pia->username() == "Piadora" && !pia->allow_name_change());
    CHECK(headers_sent_to(31) == (std::vector<uint16_t>{out::ROOM_USER_NAME_CHANGED, out::NAME_CHANGED, out::USER_DATA}));
    CHECK(g_hotel.users.rename(*pia, "piadora") == hotel::UserStore::Renamed::ok && pia->username() == "piadora");
    CHECK(g_hotel.users.rename(*pia, "quin") == hotel::UserStore::Renamed::taken);
    CHECK(g_hotel.users.rename(*rex, "rexy") == hotel::UserStore::Renamed::not_allowed && rex->username() == "rex");
    g_hotel.friends.unfriend(pia->id, quin->id);
    end({30, 31, 32});
}

}  // namespace

int main() {
    return run_tests({
        {"names_by_index", names_by_index},
        {"club_period_arithmetic", club_period_arithmetic},
        {"club_shows_in_userclub_and_permissions", club_shows_in_userclub_and_permissions},
        {"achievements_from_redis", achievements_from_redis},
        {"achievement_list_follows_progress", achievement_list_follows_progress},
        {"request_achievements", request_achievements},
        {"request_credits", request_credits},
        {"progressing_an_achievement", progressing_an_achievement},
        {"client_settings", client_settings},
        {"profile_and_relationships", profile_and_relationships},
        {"new_user_tour", new_user_tour},
        {"changing_one_s_name", changing_one_s_name},
    });
}
