// host_test: link hotel_core, own redis
// The achievement lists (InventoryAchievements at login, AchievementList when asked; hotel/users/achievements.cpp) are built from a
// reading of every achievement a batch at a time (HSCAN, ACHIEVEMENTS_BATCH), so all of them are never in memory at once; the lists
// come out as the all-at-once composers write them, each achievement once even when HSCAN repeats one. Lists asked for before a
// reading's first batch share it, those asked for later wait for the next; a user's lists waiting are bounded; Redis down sends
// them empty.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "fake_redis.hpp"
#include "helpers.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/composers.hpp"

namespace {

// More achievements than one batch holds, as scripts/load_achievements.py writes them.
constexpr int ACHIEVEMENTS = int(core::ACHIEVEMENTS_BATCH) * 2 + 3;

fake_redis::Hash achievements_hash() {
    fake_redis::Hash h;
    for (int i = 1; i <= ACHIEVEMENTS; i++) {
        char name[16];
        std::snprintf(name, sizeof name, "Ach%03d", i);
        h[name] = std::to_string(i) + "|explore|1:" + std::to_string(i) + ":0:0:10,2:" + std::to_string(i * 2) + ":5:0:10";
    }
    return h;
}

bool begins_reading(const fake_redis::Query& q) {
    return q.commands.size() == 1 && q.commands[0].size() == 5 && q.commands[0][0] == "HSCAN" && q.commands[0][1] == "achievements" &&
           q.commands[0][2] == "0";
}

// Answers every query, as Redis up or down; how many readings of every achievement began, and the most under way at once.
struct Readings {
    int begun = 0;
    int batches = 0;
};
Readings answer_counting(bool up = true) {
    Readings r;
    while (!fake_redis::queries.empty()) {
        const fake_redis::Query& q = fake_redis::queries.front();
        r.begun += begins_reading(q);
        r.batches += q.commands.size() == 1 && q.commands[0][0] == "HSCAN";
        fake_redis::answer(up);
    }
    return r;
}

// The bodies of the packets with this header sent to conn, in order.
std::vector<std::vector<uint8_t>> sent_to(int conn, uint16_t header) {
    std::vector<std::vector<uint8_t>> out;
    for (const fake::Sent& s : fake::sent)
        if (s.conn == conn && header_of(s) == header) out.emplace_back(s.bytes.begin() + 6, s.bytes.end());
    return out;
}

int32_t count_of(const std::vector<uint8_t>& body) { return body.size() >= 4 ? BodyReader{body, 0}.i32() : -1; }

// What the all-at-once composers write from the whole hash, without its 6-byte length and header.
template <class MakeComposer>
std::vector<uint8_t> whole(MakeComposer make) {
    fake_redis::Hash h = achievements_hash();
    std::vector<hotel::Achievement> all;
    for (const auto& [name, value] : h) {
        hotel::Achievement a;
        CHECK(hotel::parse_achievement(name, value, a));
        all.push_back(a);
    }
    const auto composer = make(std::span<const hotel::Achievement>(all));
    hotel::Writer m = hotel::Writer::measuring();
    composer.compose(m);
    std::vector<uint8_t> bytes(m.size());
    hotel::Writer w{bytes};
    composer.compose(w);
    return {bytes.begin() + 6, bytes.end()};
}

// The talent tracks (hotel/users/talents.hpp) are read once and kept; asked for while a reading is under way, they wait for it.
void talent_tracks_are_read_once() {
    begin();
    fake_redis::lists = {{"talents:citizenship", {}}};
    const char* names[] = {"judy", "ken", "lou"};
    for (int i = 0; i < 3; i++) CHECK(login(10 + i, token_for(names[i])));
    fake_redis::answer_all();
    const std::string track = "citizenship";
    std::vector<uint8_t> body = {0, uint8_t(track.size())};
    body.insert(body.end(), track.begin(), track.end());
    const auto readings = [] {
        int n = 0;
        for (const fake_redis::Query& q : fake_redis::queries)
            n += q.commands.size() == 1 && q.commands[0] == core::redis::Command{"LRANGE", "talents:citizenship", "0", "-1"};
        return n;
    };
    for (int c = 10; c < 13; c++) CHECK(hotel::on_message(g_hotel, c, packet_with(hotel::packets::in::GET_TALENT_TRACK, body)));
    CHECK(readings() == 1);
    fake_redis::answer_all();
    CHECK(hotel::on_message(g_hotel, 10, packet_with(hotel::packets::in::GET_TALENT_TRACK, body)));
    CHECK(readings() == 0);  // kept
    fake_redis::answer_all();
    end({10, 11, 12});
}

void logins_share_one_reading() {
    begin();
    fake_redis::hashes = {{"achievements", achievements_hash()}};
    const char* names[] = {"alice", "bob", "carol", "dave"};
    for (int i = 0; i < 4; i++) CHECK(login(1 + i, token_for(names[i])));
    const Readings r = answer_counting();
    CHECK(r.begun == 1 && r.batches == 3);
    const std::vector<uint8_t> expected = whole([](auto all) { return hotel::InventoryAchievementsComposer{all}; });
    for (int c = 1; c <= 4; c++) {
        const auto lists = sent_to(c, out::INVENTORY_ACHIEVEMENTS);
        CHECK(lists.size() == 1 && count_of(lists[0]) == ACHIEVEMENTS && lists[0] == expected);
    }
    CHECK(!g_hotel.achievements.lists.on && g_hotel.achievements.lists.waiting.empty() && g_hotel.achievements.lists.next.empty());

    // The window, with alice's progress in it; nothing is kept between readings, so it reads again.
    hotel::User* alice = g_hotel.users.find_by_username("alice");
    CHECK(alice != nullptr);
    if (alice) alice->set_achievement_progress(5, 7);
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 1, request_packet(hotel::packets::in::REQUEST_ACHIEVEMENTS)));
    CHECK(answer_counting().begun == 1);
    const auto window = sent_to(1, out::ACHIEVEMENT_LIST);
    if (alice) CHECK(window.size() == 1 && window[0] == whole([&](auto all) { return hotel::AchievementListComposer{*alice, all}; }));
    end({1, 2, 3, 4});
}

// The connections with an InventoryAchievements in their outbox, waiting to be flushed.
int lists_in_outboxes() {
    int n = 0;
    for (const hotel::Connection& c : g_hotel.clients) {
        if (c.fd < 0) continue;
        for (const core::Packet& p : c.outbox)
            if (p.size >= 6 && uint16_t(p.span()[4] << 8 | p.span()[5]) == out::INVENTORY_ACHIEVEMENTS) {
                n++;
                break;
            }
    }
    return n;
}

// The lists a reading has built go out one a turn: each is flushed before the next is composed, so they are never all held at once.
void lists_go_out_one_a_turn() {
    begin();
    fake_redis::hashes = {{"achievements", achievements_hash()}};
    const char* names[] = {"mia", "ned", "oli", "pam"};
    for (int i = 0; i < 4; i++) CHECK(login(20 + i, token_for(names[i])));
    // Up to the reading's last batch.
    for (;;) {
        CHECK(!fake_redis::queries.empty());
        if (fake_redis::queries.empty()) return end({20, 21, 22, 23});
        const fake_redis::Query& q = fake_redis::queries.front();
        if (q.commands.size() == 1 && q.commands[0][0] == "HSCAN" && fake_redis::reply_to(q.commands[0]).items[0].str == "0") break;
        fake_redis::answer();
    }
    // That one answered in place, without running what it posts: the first list is queued, the rest wait for their turns.
    fake_redis::Query last = std::move(fake_redis::queries.front());
    fake_redis::queries.pop_front();
    core::redis::Result r;
    r.ok = true;
    r.replies.push_back(fake_redis::reply_to(last.commands[0]));
    last.done(r);
    CHECK(lists_in_outboxes() == 1);
    fake::run_posted();
    CHECK(lists_in_outboxes() == 0);
    for (int c = 20; c < 24; c++) CHECK(sent_to(c, out::INVENTORY_ACHIEVEMENTS).size() == 1);
    end({20, 21, 22, 23});
}

void repeated_ones_are_left_out() {
    begin();
    fake_redis::hashes = {{"achievements", achievements_hash()}};
    fake_redis::hscan_repeats = true;
    CHECK(login(5, token_for("erin")));
    answer_counting();
    fake_redis::hscan_repeats = false;
    const auto lists = sent_to(5, out::INVENTORY_ACHIEVEMENTS);
    CHECK(lists.size() == 1 && lists[0] == whole([](auto all) { return hotel::InventoryAchievementsComposer{all}; }));
    end({5});
}

void later_lists_wait_for_the_next_reading() {
    begin();
    fake_redis::hashes = {{"achievements", achievements_hash()}};
    CHECK(login(6, token_for("frank")));
    // Up to the reading's first batch, which the login's earlier queries come before.
    while (!fake_redis::queries.empty() && !begins_reading(fake_redis::queries.front())) fake_redis::answer();
    CHECK(!fake_redis::queries.empty());
    fake_redis::answer();  // the first batch: the reading has begun
    CHECK(g_hotel.achievements.lists.begun);
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 6, request_packet(hotel::packets::in::REQUEST_ACHIEVEMENTS)));
    CHECK(g_hotel.achievements.lists.next.size() == 1);
    const Readings r = answer_counting();
    CHECK(r.begun == 1);  // the next one
    const auto inventory = sent_to(6, out::INVENTORY_ACHIEVEMENTS);
    const auto window = sent_to(6, out::ACHIEVEMENT_LIST);
    CHECK(inventory.size() == 1 && count_of(inventory[0]) == ACHIEVEMENTS && window.size() == 1 && count_of(window[0]) == ACHIEVEMENTS);
    end({6});
}

void lists_waiting_are_bounded() {
    begin();
    fake_redis::hashes = {{"achievements", achievements_hash()}};
    CHECK(login(7, token_for("grace")));
    answer_counting();
    fake::sent.clear();
    // While a reading is under way, one user's lists past MAX_QUERIES_PER_USER are sent at once, empty.
    const int asked = int(hotel::MAX_QUERIES_PER_USER) + 4;
    for (int i = 0; i < asked; i++) CHECK(hotel::on_message(g_hotel, 7, request_packet(hotel::packets::in::REQUEST_ACHIEVEMENTS)));
    fake::run_posted();
    auto window = sent_to(7, out::ACHIEVEMENT_LIST);
    CHECK(window.size() == 4 && std::ranges::all_of(window, [](const auto& b) { return count_of(b) == 0; }));
    fake::sent.clear();
    CHECK(answer_counting().begun == 1);
    window = sent_to(7, out::ACHIEVEMENT_LIST);
    CHECK(window.size() == hotel::MAX_QUERIES_PER_USER &&
          std::ranges::all_of(window, [](const auto& b) { return count_of(b) == ACHIEVEMENTS; }));
    end({7});
}

void redis_down_sends_them_empty() {
    begin();
    fake_redis::hashes = {{"achievements", achievements_hash()}};
    CHECK(login(8, token_for("heidi")));
    CHECK(login(9, token_for("ivan")));
    answer_counting(false);
    for (int c : {8, 9}) {
        const auto lists = sent_to(c, out::INVENTORY_ACHIEVEMENTS);
        CHECK(lists.size() == 1 && count_of(lists[0]) == 0);
    }
    CHECK(!g_hotel.achievements.lists.on);

    // Down after the first batch: still empty, not the first batch's.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 8, request_packet(hotel::packets::in::REQUEST_ACHIEVEMENTS)));
    fake_redis::answer();
    answer_counting(false);
    const auto window = sent_to(8, out::ACHIEVEMENT_LIST);
    CHECK(window.size() == 1 && count_of(window[0]) == 0);

    // A user who leaves while their list waits gets nothing; the others still do.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 8, request_packet(hotel::packets::in::REQUEST_ACHIEVEMENTS)));
    CHECK(hotel::on_message(g_hotel, 9, request_packet(hotel::packets::in::REQUEST_ACHIEVEMENTS)));
    fake::run_posted();
    fake_redis::answer();
    end({8});
    CHECK(answer_counting().begun == 0);
    CHECK(sent_to(8, out::ACHIEVEMENT_LIST).empty());
    const auto bobs = sent_to(9, out::ACHIEVEMENT_LIST);
    CHECK(bobs.size() == 1 && count_of(bobs[0]) == ACHIEVEMENTS);
    end({9});
}

}  // namespace

int main() {
    return run_tests({{"talent_tracks_are_read_once", talent_tracks_are_read_once},
                      {"logins_share_one_reading", logins_share_one_reading},
                      {"lists_go_out_one_a_turn", lists_go_out_one_a_turn},
                      {"repeated_ones_are_left_out", repeated_ones_are_left_out},
                      {"later_lists_wait_for_the_next_reading", later_lists_wait_for_the_next_reading},
                      {"lists_waiting_are_bounded", lists_waiting_are_bounded},
                      {"redis_down_sends_them_empty", redis_down_sends_them_empty}});
}
