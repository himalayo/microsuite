// host_test: link hotel_core
// hotel/persist: a hotel saved to a fake Redis and loaded into another, removals and ids that are not reused, one transaction at a
// time, a failed one tried again whole, and not loading when Redis cannot be read.
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "core/accounts.hpp"
#include "helpers.hpp"
#include "hotel/persist/persist.hpp"
#include "platform/platform.hpp"

namespace {

using core::redis::Command;
using core::redis::Done;
using core::redis::Result;
using core::resp::Reply;

// The commands hotel/persist sends, on maps. Replies come through platform::post, as from the real client.
struct FakeRedis {
    std::map<std::string, std::map<std::string, std::string>> hashes;
    std::map<std::string, std::map<std::string, int64_t>> zsets;
    bool down = false;  // every request fails
    bool hold = false;  // replies wait for release()
    int execs = 0;      // transactions run
    std::vector<std::function<void()>> held;

    hotel::persist::Query query() {
        return [this](std::vector<Command> commands, Done done) {
            Result r;
            if (!down) {
                r.ok = true;
                bool in_multi = false;
                std::vector<Command> queued;
                for (const Command& c : commands) {
                    if (c[0] == "MULTI") {
                        in_multi = true;
                        r.replies.push_back(status("OK"));
                    } else if (c[0] == "EXEC") {
                        Reply all{.type = Reply::Type::Array};
                        for (const Command& q : queued) all.items.push_back(run(q));
                        r.replies.push_back(std::move(all));
                        in_multi = false;
                        execs++;
                    } else if (in_multi) {
                        queued.push_back(c);
                        r.replies.push_back(status("QUEUED"));
                    } else {
                        r.replies.push_back(run(c));
                    }
                }
            }
            auto deliver = [r = std::move(r), done = std::move(done)]() mutable { done(r); };
            if (hold)
                held.push_back([deliver = std::move(deliver)]() mutable { platform::post(std::move(deliver)); });
            else
                platform::post(std::move(deliver));
            return true;
        };
    }
    void release() {
        for (auto& h : std::exchange(held, {})) h();
    }

    static Reply status(const char* s) { return {.type = Reply::Type::Status, .str = s}; }
    static Reply bulk(std::string s) { return {.type = Reply::Type::Bulk, .str = std::move(s)}; }
    static Reply integer(int64_t n) { return {.type = Reply::Type::Integer, .integer = n}; }

    Reply run(const Command& c) {
        if (c[0] == "HSET") {
            for (size_t i = 2; i + 1 < c.size(); i += 2) hashes[c[1]][c[i]] = c[i + 1];
            return integer(1);
        }
        if (c[0] == "HDEL") return integer(int64_t(hashes[c[1]].erase(c[2])));
        if (c[0] == "HGETALL") {
            Reply a{.type = Reply::Type::Array};
            for (const auto& [f, v] : hashes[c[1]]) {
                a.items.push_back(bulk(f));
                a.items.push_back(bulk(v));
            }
            return a;
        }
        if (c[0] == "ZADD") {
            zsets[c[1]][c[3]] = std::stoll(c[2]);
            return integer(1);
        }
        if (c[0] == "ZREM") return integer(int64_t(zsets[c[1]].erase(c[2])));
        if (c[0] == "ZRANGE") {  // 0 -1 WITHSCORES
            std::vector<std::pair<int64_t, std::string>> by_score;
            for (const auto& [m, s] : zsets[c[1]]) by_score.emplace_back(s, m);
            std::ranges::sort(by_score);
            Reply a{.type = Reply::Type::Array};
            for (const auto& [s, m] : by_score) {
                a.items.push_back(bulk(m));
                a.items.push_back(bulk(std::to_string(s)));
            }
            return a;
        }
        return {.type = Reply::Type::Error, .str = "ERR unknown command"};
    }
};

// A hotel with its accounts and a Saver on db, started; whether it loaded.
struct Saved {
    hotel::Hotel h;
    core::AccountStore accounts;
    hotel::persist::Saver saver;
    bool loaded = false;

    explicit Saved(FakeRedis& db) : saver(h, accounts, {db.query()}) {
        saver.start([this](bool ok) { loaded = ok; });
        fake::run_posted();
    }
};

FakeRedis g_db;

void saves_and_loads() {
    begin();
    auto a = std::make_unique<Saved>(g_db);
    CHECK(a->loaded && a->saver.saving() && a->saver.idle());

    CHECK(a->accounts.add("Alice", "password one") == core::AccountStore::Added::ok);
    CHECK(a->accounts.add_configured("admin", "x") == core::AccountStore::Added::ok);  // never saved
    hotel::User* alice = a->h.users.add("Alice");
    hotel::User* bob = a->h.users.add("Bob");
    hotel::User* carol = a->h.users.add("Carol");
    alice->set_motto("saved");
    alice->set_look("hd-180-1");
    alice->set_gender("F");
    alice->set_credits(1234);
    alice->set_home_room(7);
    alice->add_currency(5, 30);
    alice->set_achievement_progress(9, 4);
    alice->set_achievement_score(55);
    alice->set_rank(hotel::RANKS[6]);
    const int32_t badge_id = alice->inventory.badges.add("ACH_Test1").id;
    const int32_t chair_id = alice->inventory.items.add(30)->id;
    const int32_t note_id = alice->inventory.items.add(1, "FFFF33")->id;
    const int32_t rare_id = alice->inventory.items.add(1627, "", 3, 100)->id;
    CHECK(a->h.friends.befriend(alice->id, bob->id));
    CHECK(a->h.friends.set_relation(alice->id, bob->id, hotel::Relation::Heart));
    CHECK(a->h.friends.request_friendship(carol->id, alice->id));
    hotel::Room* den = a->h.rooms.create(alice->id, "Alice", "Den", "a room", "model_a", 2, 10, 1);
    den->tags = {"one", "two"};  // after create: what is written is the state when the event is done
    fake::run_posted();
    CHECK(a->saver.idle());
    CHECK(a->saver.transactions() == 1 && g_db.execs == 1);  // everything of one event, in one transaction
    CHECK(g_db.hashes["hotel:accounts"].size() == 1 && g_db.hashes["hotel:accounts"].contains("Alice"));
    CHECK(g_db.hashes["hotel:users"].size() == 3);

    // Another hotel, from what was saved.
    Saved b(g_db);
    CHECK(b.loaded);
    const core::Account* acc = b.accounts.check("alice", "password one");
    CHECK(acc && std::string_view(acc->username) == "Alice" && !b.accounts.check("Alice", "wrong password"));
    CHECK(!b.accounts.find("admin"));
    const hotel::User* alice2 = b.h.users.find_by_username("Alice");
    CHECK(alice2 && alice2->id == alice->id && alice2->motto() == "saved" && alice2->look() == "hd-180-1" &&
          alice2->gender() == "F");
    CHECK(alice2 && alice2->credits() == 1234 && alice2->home_room() == 7 && alice2->currency(5) == 30 &&
          alice2->achievement_progress(9) == 4 && alice2->achievement_score() == 55 && alice2->rank().id == hotel::RANKS[6].id);
    CHECK(alice2 && !alice2->online());  // loaded offline
    const hotel::inventory::Badge* badge = alice2 ? alice2->inventory.badges.find("ACH_Test1") : nullptr;
    CHECK(badge && badge->id == badge_id);
    // The furniture, in order, with its state and limited edition.
    const auto items = alice2 ? alice2->inventory.items.items() : std::span<const hotel::inventory::Item>{};
    CHECK(items.size() == 3);
    if (items.size() == 3) {
        CHECK(items[0].id == chair_id && items[0].definition_id == 30 && items[0].extradata == "0" && !items[0].limited());
        CHECK(items[1].id == note_id && items[1].definition_id == 1 && items[1].extradata == "FFFF33");
        CHECK(items[2].id == rare_id && items[2].limited_number == 3 && items[2].limited_stack == 100);
    }
    CHECK(b.h.friends.are_friends(alice->id, bob->id) && b.h.friends.relation(alice->id, bob->id) == hotel::Relation::Heart &&
          b.h.friends.relation(bob->id, alice->id) == hotel::Relation::None);
    CHECK(b.h.friends.has_request(carol->id, alice->id));
    const hotel::Room* den2 = b.h.rooms.find(den->id);
    CHECK(den2 && den2->name == "Den" && den2->owner_name == "Alice" && den2->category == 2 && den2->users_max == 10 &&
          den2->trade_mode == 1 && den2->tags == (std::vector<std::string>{"one", "two"}));
    CHECK(b.saver.idle() && b.saver.transactions() == 0);  // loading writes nothing
    CHECK(b.h.users.add("Dave")->id == carol->id + 1);

    // Changes after loading are saved too: a relation picked, a request answered.
    hotel::User* carol2 = b.h.users.find_by_username("Carol");
    CHECK(b.h.friends.befriend(carol2->id, alice->id));
    hotel::User* alice3 = b.h.users.find_by_username("Alice");
    alice3->inventory.badges.rename(*alice3->inventory.badges.find("ACH_Test1"), "ACH_Test2");  // only the badge: saved too
    fake::run_posted();
    CHECK(g_db.zsets["hotel:friend_requests"].empty() && g_db.hashes["hotel:friendships"].size() == 2);
    CHECK(g_db.hashes["hotel:users"][std::to_string(alice->id)].find("ACH_Test2") != std::string::npos);
    fake::run_posted();
}

void removed_and_ids_not_reused() {
    begin();
    Saved a(g_db);
    CHECK(a.loaded);
    hotel::User* dave = a.h.users.find_by_username("Dave");
    hotel::User* alice = a.h.users.find_by_username("Alice");
    const int32_t dave_id = dave->id;
    CHECK(a.h.friends.befriend(dave_id, alice->id));
    fake::run_posted();
    CHECK(g_db.hashes["hotel:friendships"].contains(std::to_string(alice->id) + ":" + std::to_string(dave_id)));
    CHECK(hotel::remove_user(a.h, dave->ref()));  // the newest user
    CHECK(a.h.rooms.remove(1));
    fake::run_posted();
    CHECK(!g_db.hashes["hotel:users"].contains(std::to_string(dave_id)));
    CHECK(!g_db.hashes["hotel:friendships"].contains(std::to_string(alice->id) + ":" + std::to_string(dave_id)));
    CHECK(g_db.hashes["hotel:rooms"].empty());

    Saved b(g_db);
    CHECK(b.loaded && !b.h.users.find_by_username("Dave") && !b.h.rooms.find(1));
    CHECK(b.h.users.add("Erin")->id == dave_id + 1);  // not Dave's again
    CHECK(b.h.rooms.create(1, "Alice", "New", "", "model_a", 1, 25, 0)->id == 2);
    fake::run_posted();
}

void one_transaction_at_a_time() {
    begin();
    Saved a(g_db);
    hotel::User* alice = a.h.users.find_by_username("Alice");
    const int before = g_db.execs;
    g_db.hold = true;
    alice->set_motto("first");
    fake::run_posted();  // in flight
    alice->set_motto("second");
    alice->set_credits(1);
    fake::run_posted();  // waits for the first
    CHECK(g_db.execs == before + 1 && !a.saver.idle());
    g_db.release();
    g_db.hold = false;
    fake::run_posted();  // the first answered: the second goes
    CHECK(g_db.execs == before + 2 && a.saver.idle() && a.saver.transactions() == 2);
    Saved b(g_db);
    CHECK(b.h.users.find_by_username("Alice")->motto() == "second" && b.h.users.find_by_username("Alice")->credits() == 1);
}

void failed_transaction_tried_again() {
    begin();
    Saved a(g_db);
    hotel::User* alice = a.h.users.find_by_username("Alice");
    hotel::User* bob = a.h.users.find_by_username("Bob");
    g_db.down = true;
    alice->set_credits(500);  // a trade: both sides in one event
    bob->set_credits(900);
    fake::run_posted();
    CHECK(a.saver.failures() == 1 && !a.saver.idle());
    a.saver.housekeeping();
    fake::run_posted();
    CHECK(a.saver.failures() == 2);
    g_db.down = false;
    bob->set_motto("after");  // meanwhile
    fake::run_posted();       // its own commit: the failed changes go with it
    CHECK(a.saver.idle());
    Saved b(g_db);
    const hotel::User* alice2 = b.h.users.find_by_username("Alice");
    const hotel::User* bob2 = b.h.users.find_by_username("Bob");
    CHECK(alice2->credits() == 500 && bob2->credits() == 900 && bob2->motto() == "after");
}

void not_loaded_without_redis() {
    begin();
    g_db.down = true;
    Saved a(g_db);
    CHECK(!a.loaded && !a.saver.saving());
    g_db.down = false;
    a.saver.start([&a](bool ok) { a.loaded = ok; });  // again, once it is back
    fake::run_posted();
    CHECK(a.loaded && a.h.users.find_by_username("Alice"));

    hotel::Hotel busy;  // a hotel that already has users is not loaded over
    core::AccountStore accounts;
    busy.users.add("Zed");
    hotel::persist::Saver s(busy, accounts, {g_db.query()});
    bool loaded = true;
    s.start([&loaded](bool ok) { loaded = ok; });
    fake::run_posted();
    CHECK(!loaded && !s.saving());
}

void records_round_trip() {
    hotel::User u;
    CHECK(!hotel::persist::user_from_json("not json", u) && !hotel::persist::user_from_json("[1]", u));
    CHECK(hotel::persist::user_from_json(R"({"credits": 42, "rank": 999, "gender": "X", "achievements": [[1, 2], "junk"]})", u));
    CHECK(u.credits() == 42 && u.rank().id == hotel::DEFAULT_RANK.id && u.gender() == "M" && u.achievement_progress(1) == 2);
    // Items with no id, no definition or an id taken are dropped; an empty state is "0"; the inventory stops at its limit.
    hotel::User v;
    std::string many = R"({"items": [{"id": 0, "definition": 3}, {"id": 5}, {"id": 6, "definition": 3, "extradata": ""},
                                     {"id": 6, "definition": 4}, "junk", {"id": 2147483647, "definition": 3})";
    for (int i = 0; i < int(core::MAX_INVENTORY_ITEMS) + 5; i++) many += R"(, {"id": )" + std::to_string(100 + i) + R"(, "definition": 9})";
    CHECK(hotel::persist::user_from_json(many + "]}", v));
    CHECK(v.inventory.items.size() == core::MAX_INVENTORY_ITEMS && v.inventory.items.items()[0].id == 6 &&
          v.inventory.items.items()[0].definition_id == 3 && v.inventory.items.items()[0].extradata == "0");
    hotel::Room r;
    r.name = "quote \" and \\ backslash";
    r.state = hotel::RoomState::Password;
    hotel::Room r2;
    CHECK(hotel::persist::room_from_json(hotel::persist::room_to_json(r), r2) && r2.name == r.name &&
          r2.state == hotel::RoomState::Password);
}

}  // namespace

int main() {
    return run_tests({{"saves_and_loads", saves_and_loads},
                      {"removed_and_ids_not_reused", removed_and_ids_not_reused},
                      {"one_transaction_at_a_time", one_transaction_at_a_time},
                      {"failed_transaction_tried_again", failed_transaction_tried_again},
                      {"not_loaded_without_redis", not_loaded_without_redis},
                      {"records_round_trip", records_round_trip}});
}
