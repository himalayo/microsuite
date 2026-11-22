// host_test: link hotel_core
// The user's club, credits and achievements.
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
    CHECK(login(34, token_for("dave")));
    fake::run_posted();
    hotel::User* dave = g_hotel.users.find_by_username("dave");
    CHECK(dave != nullptr);
    if (!dave) return end({34});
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
    hotel::User* dave = g_hotel.users.find_by_username("dave");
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

}  // namespace

int main() {
    return run_tests({
        {"club_period_arithmetic", club_period_arithmetic},
        {"club_shows_in_userclub_and_permissions", club_shows_in_userclub_and_permissions},
        {"achievements_from_redis", achievements_from_redis},
        {"achievement_list_follows_progress", achievement_list_follows_progress},
        {"request_achievements", request_achievements},
        {"request_credits", request_credits},
        {"progressing_an_achievement", progressing_an_achievement},
    });
}
