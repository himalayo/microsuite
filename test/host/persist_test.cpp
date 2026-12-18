// host_test: link hotel_core
// hotel/persist: a hotel saved to a fake Redis and loaded into another, removals and ids that are not reused, one transaction at a
// time, a failed one tried again whole, and not loading when Redis cannot be read.
#include <cstdlib>
#include <ctime>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "core/accounts.hpp"
#include "core/clock.hpp"
#include "helpers.hpp"
#include "hotel/forums/forum.hpp"
#include "hotel/groups/group.hpp"
#include "hotel/navigator/navigator.hpp"
#include "hotel/pets/pet.hpp"
#include "hotel/persist/persist.hpp"
#include "hotel/navigator/state.hpp"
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
                // As the reader gives a value longer than it reads (core/resp.hpp).
                a.items.push_back(v.size() > core::RESP_MAX_BULK ? Reply{.type = Reply::Type::Error, .str = std::string(core::resp::TOO_LONG)}
                                                                 : bulk(v));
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
    core::AccountStore accounts;
    hotel::Hotel h{accounts};
    hotel::persist::Saver saver;
    bool loaded = false;

    explicit Saved(FakeRedis& db) : saver(h, {db.query()}) {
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
    navigator_of(*alice).got_default_saved_searches = true;
    alice->nux = true;
    alice->settings.volume_furni = 20;
    alice->settings.old_chat = true;
    alice->settings.chat_color = 7;
    alice->ignored = {9, 4};
    a->h.next_saved_search_id = 4;  // as the base data's users_saved_searches
    CHECK(hotel::add_saved_search(a->h, *alice, "official-root", ""));
    CHECK(hotel::add_saved_search(a->h, *alice, "hotel_view", "tag:x"));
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
    // The saved searches, with their ids and the flag that the defaults were given; the hotel's next id goes on after them.
    CHECK(alice2 && navigator_of(*alice2).got_default_saved_searches && alice2->nux && navigator_of(*alice2).saved_searches.size() == 2);
    CHECK(alice2 && alice2->settings.volume_furni == 20 && alice2->settings.old_chat && alice2->settings.chat_color == 7 &&
          alice2->settings.volume_system == 100 && alice2->settings.ui_flags == 1 &&
          alice2->ignored == (std::vector<int32_t>{9, 4}));
    if (alice2 && navigator_of(*alice2).saved_searches.size() == 2)
        CHECK(navigator_of(*alice2).saved_searches[0].id == 4 && navigator_of(*alice2).saved_searches[0].code == "official-root" &&
              navigator_of(*alice2).saved_searches[1].id == 5 && navigator_of(*alice2).saved_searches[1].filter == "tag:x");
    CHECK(b.h.next_saved_search_id == 6 && g_db.hashes["hotel:counters"]["next_saved_search"] == "6");
    CHECK(b.h.users.find_by_username("Bob") && !navigator_of(*b.h.users.find_by_username("Bob")).got_default_saved_searches);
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

    // A counter behind the saved ids (an older save, or one edited by hand) is moved past them, so none is handed out twice.
    g_db.hashes["hotel:counters"]["next_saved_search"] = "1";
    Saved c(g_db);
    CHECK(c.loaded && c.h.next_saved_search_id == 6);
    fake::run_posted();
}

// A group's forum: its threads, their posts (each its own record, loaded after its thread and in order), who looked at it, and the
// ids after them; gone with the group.
void forums_saved_and_loaded() {
    begin();
    FakeRedis db;
    auto a = std::make_unique<Saved>(db);
    hotel::User* ann = a->h.users.add("Ann");
    hotel::Room* room = a->h.rooms.create(ann->id, "Ann", "Club", "", "model_a", 1, 10, 0);
    hotel::Group& g = a->h.groups.create();
    g.owner_id = ann->id;
    g.room_id = room->id;
    g.forum = true;
    a->h.groups.changed(g);
    const std::string message = "a message long enough to post";
    hotel::ForumThread* t = a->h.forums.start(g.id, ann->id, "a fine subject", message, 100);
    for (int i = 0; i < 3; i++) a->h.forums.reply(*t, ann->id, message + std::to_string(i), 200 + i);
    t->pinned = true;
    a->h.forums.changed(*t);
    a->h.forums.viewed(g.id, ann->id, 300);
    fake::run_posted();
    CHECK(a->saver.idle() && db.hashes["hotel:forum_threads"].size() == 1 && db.hashes["hotel:forum_posts"].size() == 4);
    CHECK(db.hashes["hotel:forum_views"].size() == 1);

    Saved b(db);
    CHECK(b.loaded);
    const auto threads = b.h.forums.threads_of(g.id);
    CHECK(threads.size() == 1);
    if (threads.size() == 1) {
        const hotel::ForumThread& t2 = *threads[0];
        CHECK(t2.id == t->id && t2.subject == "a fine subject" && t2.pinned && t2.posts.size() == 4);
        for (size_t i = 0; i < t2.posts.size() && i < t->posts.size(); i++)
            CHECK(t2.posts[i].id == t->posts[i].id && t2.posts[i].index == int32_t(i) && t2.posts[i].message == t->posts[i].message);
    }
    CHECK(b.h.forums.last_view(g.id, ann->id) == 300);
    CHECK(b.h.forums.next_thread_id() == t->id + 1 && b.h.forums.next_post_id() == t->posts.back().id + 1);
    CHECK(b.saver.idle() && b.saver.transactions() == 0);

    // The group gone: its forum with it, in Redis too.
    b.h.groups.remove(g.id);
    fake::run_posted();
    CHECK(b.h.forums.threads_of(g.id).empty() && db.hashes["hotel:forum_threads"].empty() && db.hashes["hotel:forum_posts"].empty());
    CHECK(db.hashes["hotel:forum_views"].empty());
    fake::run_posted();
}

// A pet in a room and one in its owner's inventory, saved and loaded; one whose room is gone back in the inventory, and one whose
// owner is gone not loaded.
void pets_saved_and_loaded() {
    begin();
    FakeRedis db;
    auto a = std::make_unique<Saved>(db);
    hotel::User* ann = a->h.users.add("Ann");
    hotel::Room* room = a->h.rooms.create(ann->id, "Ann", "Kennel", "", "model_a", 1, 10, 0);
    hotel::Pet* rex = a->h.pets.store.restore(3);
    hotel::Pet* tom = a->h.pets.store.restore(4);
    rex->owner_id = tom->owner_id = ann->id;
    rex->room_id = room->id;
    rex->name = "Rex";
    rex->x = 2;
    rex->respect = 5;
    tom->name = "Tom";
    tom->type = 1;
    a->h.pets.store.changed(*rex);
    a->h.pets.store.changed(*tom);
    fake::run_posted();
    CHECK(a->saver.idle() && db.hashes["hotel:pets"].size() == 2);

    Saved b(db);
    CHECK(b.loaded);
    const hotel::Pet* rex2 = b.h.pets.store.find(3);
    const hotel::Pet* tom2 = b.h.pets.store.find(4);
    CHECK(rex2 && rex2->name == "Rex" && rex2->room_id == room->id && rex2->x == 2 && rex2->respect == 5 && rex2->owner_id == ann->id);
    CHECK(tom2 && tom2->name == "Tom" && tom2->type == 1 && tom2->room_id == 0);
    CHECK(b.h.pets.store.next_id() == 5 && b.saver.idle() && b.saver.transactions() == 0);

    // The room gone: its pet in the inventory, when next loaded too.
    CHECK(b.h.rooms.remove(room->id));
    fake::run_posted();
    CHECK(b.h.pets.store.find(3)->room_id == 0);
    Saved c(db);
    CHECK(c.loaded && c.h.pets.store.find(3) && c.h.pets.store.find(3)->room_id == 0);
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
    // Items: one sequence for the hotel (a static), saved as next_item, and moved on by a saved one past it.
    CHECK(g_db.hashes["hotel:counters"]["next_item"] == std::to_string(hotel::inventory::ItemsComponent::next_id()));
    const int32_t later = hotel::inventory::ItemsComponent::next_id() + 1000;
    g_db.hashes["hotel:counters"]["next_item"] = std::to_string(later);
    // Badges likewise, as next_badge.
    CHECK(g_db.hashes["hotel:counters"]["next_badge"] == std::to_string(hotel::inventory::BadgesComponent::next_id()));
    const int32_t later_badge = hotel::inventory::BadgesComponent::next_id() + 1000;
    g_db.hashes["hotel:counters"]["next_badge"] = std::to_string(later_badge);
    Saved c(g_db);
    CHECK(c.loaded && hotel::inventory::ItemsComponent::next_id() == later);
    CHECK(hotel::inventory::BadgesComponent::next_id() == later_badge);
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

    core::AccountStore accounts;
    hotel::Hotel busy{accounts};  // a hotel that already has users is not loaded over
    busy.users.add("Zed");
    hotel::persist::Saver s(busy, {g_db.query()});
    bool loaded = true;
    s.start([&loaded](bool ok) { loaded = ok; });
    fake::run_posted();
    CHECK(!loaded && !s.saving());
}

// A record past what a load reads is not saved: the one before it stays. One that is in Redis anyway (saved by an older hotel, or
// by hand) is skipped when the hotel loads, and the rest is loaded: it does not keep the whole hotel from starting.
void too_long_records() {
    begin();
    g_db = FakeRedis{};
    {
        auto a = std::make_unique<Saved>(g_db);
        CHECK(a->loaded);
        hotel::User* alice = a->h.users.add("Alice");
        hotel::Room* den = a->h.rooms.create(alice->id, "Alice", "Den", "a room", "model_a", 2, 10, 1);
        hotel::Room* hall = a->h.rooms.create(alice->id, "Alice", "Hall", "a room", "model_a", 2, 10, 1);
        fake::run_posted();
        const std::string den_key = std::to_string(den->id), saved = g_db.hashes["hotel:rooms"][den_key];
        CHECK(!saved.empty() && g_db.hashes["hotel:rooms"].contains(std::to_string(hall->id)));
        den->description = std::string(core::RESP_MAX_BULK, 'x');
        a->h.rooms.changed(*den);
        fake::run_posted();
        CHECK(g_db.hashes["hotel:rooms"][den_key] == saved);  // not saved: the record before it stays

        g_db.hashes["hotel:rooms"][den_key] = R"({"name": ")" + std::string(core::RESP_MAX_BULK, 'y') + R"("})";
    }
    Saved b(g_db);
    CHECK(b.loaded && b.h.users.find_by_username("Alice"));
    CHECK(std::ranges::distance(b.h.rooms.all()) == 1 && (*b.h.rooms.all().begin()).name == "Hall");
}

void records_round_trip() {
    hotel::User u;
    CHECK(!hotel::persist::user_from_json(g_hotel, "not json", u) && !hotel::persist::user_from_json(g_hotel, "[1]", u));
    CHECK(hotel::persist::user_from_json(g_hotel, R"({"credits": 42, "rank": 999, "gender": "X", "achievements": [[1, 2], "junk"]})", u));
    CHECK(u.credits() == 42 && u.rank().id == hotel::DEFAULT_RANK.id && u.gender() == "M" && u.achievement_progress(1) == 2);
    // Items with no id, no definition or an id taken are dropped; an empty state is "0"; past the inventory's limit, all are kept.
    hotel::User v;
    std::string many = R"({"items": [{"id": 0, "definition": 3}, {"id": 5}, {"id": 6, "definition": 3, "extradata": ""},
                                     {"id": 6, "definition": 4}, "junk", {"id": 2147483647, "definition": 3})";
    for (int i = 0; i < int(core::MAX_INVENTORY_ITEMS) + 5; i++) many += R"(, {"id": )" + std::to_string(100 + i) + R"(, "definition": 9})";
    CHECK(hotel::persist::user_from_json(g_hotel, many + "]}", v));
    CHECK(v.inventory.items.size() == core::MAX_INVENTORY_ITEMS + 6 && v.inventory.items.items()[0].id == 6 &&
          v.inventory.items.items()[0].definition_id == 3 && v.inventory.items.items()[0].extradata == "0");
    hotel::Room r;
    r.name = "quote \" and \\ backslash";
    r.state = hotel::RoomState::Password;
    hotel::Room r2;
    CHECK(hotel::persist::room_from_json(g_hotel, hotel::persist::room_to_json(g_hotel, r), r2) && r2.name == r.name &&
          r2.state == hotel::RoomState::Password);
}

// A renamed user's account record moves to the new name, even when only its case changed; the user is saved under it.
void renamed_account_moves() {
    begin();
    g_db = FakeRedis{};
    {
        Saved a(g_db);
        CHECK(a.loaded);
        CHECK(a.accounts.add("Sam", "sam password") == core::AccountStore::Added::ok);
        hotel::User* sam = a.h.users.add("Sam");
        fake::run_posted();
        CHECK(g_db.hashes["hotel:accounts"].contains("Sam"));
        CHECK(a.h.users.rename(*sam, "Samwise") == hotel::UserStore::Renamed::ok);
        fake::run_posted();
        CHECK(a.saver.idle());
        CHECK(g_db.hashes["hotel:accounts"].size() == 1 && g_db.hashes["hotel:accounts"].contains("Samwise"));
        CHECK(a.h.users.rename(*sam, "samwise") == hotel::UserStore::Renamed::ok);
        fake::run_posted();
        CHECK(g_db.hashes["hotel:accounts"].size() == 1 && g_db.hashes["hotel:accounts"].contains("samwise"));
    }
    Saved b(g_db);
    CHECK(b.loaded && b.h.users.find_by_username("samwise") && !b.h.users.find_by_username("Sam"));
    CHECK(b.accounts.check("SAMWISE", "sam password") && !b.accounts.find("sam"));
    g_db = FakeRedis{};
}

// Times are Unix seconds when saved, and on core::now_us()'s clock in RAM: club periods, effects' activations, bans' ends and room
// visits.
// The offset to Unix time stays put as the clock goes through a second: taken as two whole seconds apart, it went one up or down as
// their fractions fell, and a time written twice could be written two ways (persist_fuzz found a user whose record did not settle).
void unix_offset_steady() {
    const int64_t base = fake::now_us;
    const int64_t first = core::unix_offset_s();
    for (const int64_t us : {1, 250000, 499999, 500001, 999999, 1000001}) {
        fake::now_us = base + us;
        CHECK(core::unix_offset_s() == first);
    }
    fake::now_us = base;
    fake::wall_offset_us -= 3600 * core::US_PER_S;  // the wall clock set an hour back (SNTP): a step, taken again
    CHECK(core::unix_offset_s() == first - 3600);
    fake::wall_offset_us += 3600 * core::US_PER_S;
    CHECK(core::unix_offset_s() == first);
}

void times_saved_as_unix() {
    const int64_t unix_now = core::unix_now_s();
    const int64_t now_s = core::now_us() / core::US_PER_S;
    hotel::User u;
    const std::string saved = R"({"club": [{"start": )" + std::to_string(unix_now - 3600) + R"(, "duration": 864000, "active": true},
                                          {"start": 5, "duration": 0}, "junk"],
                                  "effects": [{"effect": 4, "duration": 600, "activated": )" + std::to_string(unix_now - 100) + R"(,
                                               "total": 2}, {"effect": 9, "duration": 0}, {"effect": 0}],
                                  "created": )" + std::to_string(unix_now - 86400) + R"(, "last_online": )" +
                               std::to_string(unix_now - 7200) + R"(,
                                  "room_visits": [{"room": 7, "at": )" + std::to_string(unix_now - 60) + "}]}";
    CHECK(hotel::persist::user_from_json(g_hotel, saved, u));
    CHECK(u.inventory.club.periods().size() == 1 && u.inventory.club.active(now_s));  // the empty period is dropped
    const int64_t left = u.inventory.club.current(now_s)->remaining_s(now_s);
    CHECK(left > 864000 - 3600 - 5 && left <= 864000 - 3600 + 5);
    CHECK(u.room_visits.size() == 1 && std::abs(u.room_visits[0].at_s - (now_s - 60)) <= 5);
    CHECK(std::abs(u.created_s - (now_s - 86400)) <= 5 && std::abs(u.last_online_s - (now_s - 7200)) <= 5);
    // Activated before this run, maybe before its clock began: still running, 500 s left. One with no effect id is dropped.
    const hotel::inventory::UserEffect* fx = u.inventory.effects.find(4);
    CHECK(u.inventory.effects.effects().size() == 2 && fx && fx->activated() && fx->total == 2);
    if (fx) CHECK(std::abs(hotel::inventory::UserEffectComponent::seconds_left(*fx, now_s) - 500) <= 5);
    CHECK(u.inventory.effects.find(9) && u.inventory.effects.find(9)->permanent() && !u.inventory.effects.find(9)->activated());
    hotel::User again;
    CHECK(hotel::persist::user_from_json(g_hotel, hotel::persist::user_to_json(g_hotel, u), again));
    CHECK(again.inventory.club.periods().size() == 1 &&
          std::abs(again.inventory.club.periods()[0].start_s - u.inventory.club.periods()[0].start_s) <= 1 &&
          again.inventory.club.periods()[0].duration_s == 864000 && again.inventory.club.periods()[0].active);
    CHECK(std::abs(again.created_s - u.created_s) <= 1 && std::abs(again.last_online_s - u.last_online_s) <= 1);
    const hotel::inventory::UserEffect* fx2 = again.inventory.effects.find(4);
    CHECK(fx && fx2 && fx2->activated() && std::abs(*fx2->activated_s - *fx->activated_s) <= 1 && fx2->duration == 600 &&
          fx2->total == 2 && !again.inventory.effects.find(9)->activated());

    hotel::Room r;
    r.bans.push_back({3, "Bob", now_s + 3600});
    const std::string room = hotel::persist::room_to_json(g_hotel, r);
    const size_t end_at = room.find("\"end\":");
    CHECK(end_at != std::string::npos && std::abs(std::stoll(room.substr(end_at + 6)) - (unix_now + 3600)) <= 5);  // Unix time
    hotel::Room r2;
    CHECK(hotel::persist::room_from_json(g_hotel, room, r2) && r2.bans.size() == 1 && std::abs(r2.bans[0].end_s - (now_s + 3600)) <= 1);
}

}  // namespace

int main() {
    return run_tests({{"saves_and_loads", saves_and_loads}, {"forums_saved_and_loaded", forums_saved_and_loaded},
                      {"pets_saved_and_loaded", pets_saved_and_loaded},
                      {"removed_and_ids_not_reused", removed_and_ids_not_reused},
                      {"one_transaction_at_a_time", one_transaction_at_a_time},
                      {"failed_transaction_tried_again", failed_transaction_tried_again},
                      {"not_loaded_without_redis", not_loaded_without_redis},
                      {"too_long_records", too_long_records},
                      {"records_round_trip", records_round_trip},
                      {"renamed_account_moves", renamed_account_moves},
                      {"unix_offset_steady", unix_offset_steady}, {"times_saved_as_unix", times_saved_as_unix}});
}
