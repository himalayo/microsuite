// host_test: link hotel_core, own redis
// Host tests for the furniture definitions (hotel/items/definitions.hpp): reading furni:<id> as Arcturus reads an items_base row,
// and the DefinitionStore's cache and fetches. Redis is this file's: core::redis::query below queues each query until the test
// answers it. Run with scripts/host_test.sh.
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "core/config.hpp"
#include "core/redis.hpp"
#include "fake_platform.hpp"
#include "hotel/items/definitions.hpp"
#include "platform/platform.hpp"

using core::resp::Reply;
using hotel::items::Definition;
using hotel::items::FIELDS;
using hotel::items::FurnitureType;
using hotel::items::ItemDefinition;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                          \
        }                                                                          \
    } while (0)

using Row = std::map<std::string, std::string>;

// items_base row 1 of the base database, as scripts/load_furniture.py writes it.
Row post_it() {
    return {{"sprite_id", "1"},       {"public_name", "post.it"}, {"item_name", "post.it"}, {"type", "i"},
            {"width", "0"},           {"length", "0"},            {"stack_height", "1.00"}, {"allow_stack", "1"},
            {"allow_sit", "0"},       {"allow_lay", "0"},         {"allow_walk", "0"},      {"allow_gift", "0"},
            {"allow_trade", "0"},     {"allow_recycle", "0"},     {"allow_marketplace_sell", "1"},
            {"allow_inventory_stack", "1"}, {"interaction_type", "postit"}, {"interaction_modes_count", "1"},
            {"vending_ids", "0"},     {"multiheight", ""},        {"customparams", ""},     {"effect_id_male", "0"},
            {"effect_id_female", "0"}, {"clothing_on_walk", ""}};
}

Row with(Row row, const std::string& field, const std::string& value) {
    row[field] = value;
    return row;
}

Reply bulk(const std::string& s) {
    Reply r;
    r.type = Reply::Type::Bulk;
    r.str = s;
    return r;
}

// HMGET's reply for the row: its values in FIELDS order, nil for the fields it does not have.
Reply reply_of(const Row& row) {
    Reply r;
    r.type = Reply::Type::Array;
    for (std::string_view f : FIELDS) {
        const auto it = row.find(std::string(f));
        r.items.push_back(it == row.end() ? Reply{} : bulk(it->second));
    }
    return r;
}

Definition parse(const Row& row, int32_t id = 1) { return ItemDefinition::parse(id, reply_of(row)); }

// ---- Redis: queued until the test answers ----

struct Query {
    std::vector<core::redis::Command> commands;
    core::redis::Done done;
};
std::deque<Query> g_queries;
std::map<std::string, Row> g_redis;  // furni:<id> -> row

// Answers the oldest query from g_redis, or as Redis down; done runs once the posted work does.
void answer(bool up = true) {
    Query q = std::move(g_queries.front());
    g_queries.pop_front();
    core::redis::Result r;
    r.ok = up;
    if (up)
        for (const auto& c : q.commands) {
            const auto it = g_redis.find(c.at(1));
            r.replies.push_back(it == g_redis.end() ? reply_of({}) : reply_of(it->second));
        }
    platform::post([r = std::move(r), done = std::move(q.done)]() mutable { done(r); });
    fake::run_posted();
}

}  // namespace

namespace core::redis {
void start(Config) {}
bool query(std::vector<Command> commands, Done done) {
    if (g_queries.size() >= REDIS_MAX_QUEUED) return false;
    g_queries.push_back({std::move(commands), std::move(done)});
    return true;
}
}  // namespace core::redis

namespace {

void test_query() {
    const auto c = hotel::items::definition_query(42);
    CHECK(c.size() == 2 + FIELDS.size());
    CHECK(c[0] == "HMGET" && c[1] == "furni:42" && c[2] == "sprite_id" && c.back() == "clothing_on_walk");
}

void test_parse() {
    const Definition d = parse(post_it(), 1);
    CHECK(d);
    if (!d) return;
    CHECK(d->id() == 1 && d->sprite_id() == 1 && d->name() == "post.it" && d->public_name() == "post.it");
    CHECK(d->type() == FurnitureType::Wall);
    CHECK(d->width() == 0 && d->length() == 0 && d->height() == 1.0);
    CHECK(d->allow_stack() && !d->allow_sit() && !d->allow_lay() && !d->allow_walk() && !d->allow_gift() && !d->allow_trade());
    CHECK(!d->allow_recycle() && d->allow_marketplace() && d->allow_inventory_stack());
    CHECK(d->interaction() == "postit" && d->state_count() == 1);
    CHECK(d->vending_ids() == std::vector<int32_t>{0});  // "0" is a list of one, as Arcturus reads it
    CHECK(d->multi_heights().empty() && d->custom_params().empty() && d->clothing_on_walk().empty());
    CHECK(d->effect_male() == 0 && d->effect_female() == 0);
}

// What Arcturus's Item makes of the values the base database has.
void test_arcturus_reading() {
    CHECK(parse(with(post_it(), "type", "s"))->type() == FurnitureType::Floor);
    CHECK(parse(with(post_it(), "type", "H"))->type() == FurnitureType::HabboClub);
    CHECK(parse(with(post_it(), "type", "e"))->type() == FurnitureType::Effect);
    CHECK(parse(with(post_it(), "type", ""))->type() == FurnitureType::Floor);  // the database has one of each
    CHECK(parse(with(post_it(), "type", "2"))->type() == FurnitureType::Floor);
    CHECK(parse(with(post_it(), "type", "ss"))->type() == FurnitureType::Floor);

    CHECK(parse(with(post_it(), "allow_sit", "2"))->allow_sit());
    CHECK(parse(with(post_it(), "stack_height", "0.00"))->height() == 1e-6);
    CHECK(parse(with(post_it(), "stack_height", "-0.5"))->height() == -0.5);
    CHECK(parse(with(post_it(), "interaction_type", "Wf_Trg_Enter_Room"))->interaction() == "wf_trg_enter_room");
    CHECK(parse(with(post_it(), "interaction_type", "no_such_interaction"))->interaction() == "no_such_interaction");
    CHECK(parse(with(post_it(), "interaction_modes_count", "20000"))->state_count() == 20000);

    // vending_ids: ',' or ';', spaces dropped, trailing empty parts dropped as Java's split does.
    CHECK(parse(with(post_it(), "vending_ids", "4; 5 ,6,"))->vending_ids() == (std::vector<int32_t>{4, 5, 6}));
    CHECK(parse(with(post_it(), "vending_ids", "1 2"))->vending_ids() == std::vector<int32_t>{12});
    CHECK(parse(with(post_it(), "vending_ids", "+7"))->vending_ids() == std::vector<int32_t>{7});
    CHECK(parse(with(post_it(), "vending_ids", ""))->vending_ids().empty());
    CHECK(parse(with(post_it(), "vending_ids", ",;"))->vending_ids().empty());
    CHECK(!parse(with(post_it(), "vending_ids", ",4")));  // an empty part before the end: NumberFormatException
    CHECK(!parse(with(post_it(), "vending_ids", "4,x")));
    CHECK(!parse(with(post_it(), "vending_ids", "99999999999")));

    // multiheight: only with a ';'.
    CHECK(parse(with(post_it(), "multiheight", "0"))->multi_heights().empty());
    CHECK(parse(with(post_it(), "multiheight", "1.5"))->multi_heights().empty());
    CHECK(parse(with(post_it(), "multiheight", "1.0;0.75;0.5;0.25;0.1"))->multi_heights() ==
          (std::vector<double>{1.0, 0.75, 0.5, 0.25, 0.1}));
    CHECK(parse(with(post_it(), "multiheight", " 0 ; 1.5;"))->multi_heights() == (std::vector<double>{0, 1.5}));
    CHECK(parse(with(post_it(), "multiheight", ";;"))->multi_heights().empty());
    CHECK(!parse(with(post_it(), "multiheight", "1;;2")));
    CHECK(!parse(with(post_it(), "multiheight", "1;nan")));
    CHECK(!parse(with(post_it(), "multiheight", "1;1e999")));
    CHECK(!parse(with(post_it(), "multiheight", "1;2d")));
}

void test_malformed() {
    CHECK(!parse(with(post_it(), "sprite_id", "x")));
    CHECK(!parse(with(post_it(), "sprite_id", "")));
    CHECK(!parse(with(post_it(), "sprite_id", "2147483648")));
    CHECK(!parse(with(post_it(), "width", "32768")));  // Arcturus's getShort
    CHECK(parse(with(post_it(), "width", "-32768"))->width() == -32768);
    CHECK(!parse(with(post_it(), "effect_id_female", "1.5")));
    CHECK(!parse(with(post_it(), "allow_walk", "true")));
    CHECK(!parse(with(post_it(), "stack_height", "inf")));
    CHECK(!parse(with(post_it(), "stack_height", "1.0 ")));

    Row missing = post_it();
    missing.erase("clothing_on_walk");
    CHECK(!parse(missing));
    CHECK(!ItemDefinition::is_unknown(reply_of(missing)));

    CHECK(!parse({}) && ItemDefinition::is_unknown(reply_of({})));
    Reply nil;
    CHECK(!ItemDefinition::parse(1, nil) && !ItemDefinition::is_unknown(nil));
    Reply short_array = reply_of(post_it());
    short_array.items.pop_back();
    CHECK(!ItemDefinition::parse(1, short_array));
    Reply integer = reply_of(post_it());
    integer.items[0] = Reply{};
    integer.items[0].type = Reply::Type::Integer;
    CHECK(!ItemDefinition::parse(1, integer));
}

void test_cache() {
    hotel::items::DefinitionStore store;
    Definition a = parse(post_it(), 5);
    CHECK(store.cache(a) == a && store.find(5) == a && store.cached() == 1);
    // A second copy of the same id gives the one already held.
    CHECK(store.cache(parse(post_it(), 5)) == a);
    a.reset();
    CHECK(!store.find(5) && store.cached() == 0);
    CHECK(!store.cache(nullptr));

    // Many come and go: the expired ones are swept, and the held ones stay.
    std::vector<Definition> kept;
    for (int32_t id = 100; id < 1100; id++) {
        Definition d = store.cache(parse(post_it(), id));
        if (id % 10 == 0) kept.push_back(d);
    }
    CHECK(store.cached() == kept.size());
    for (const Definition& d : kept) CHECK(store.find(d->id()) == d);
}

void test_fetch() {
    hotel::items::DefinitionStore store;
    g_redis = {{"furni:1", post_it()}, {"furni:2", with(post_it(), "item_name", "chair")},
               {"furni:3", with(post_it(), "width", "big")}};

    // Asked twice, 1 is fetched once; 9 has no definition, 3 a malformed one.
    std::vector<Definition> got;
    bool ok = false;
    int calls = 0;
    CHECK(store.fetch({1, 9, 1, 2, 3}, [&](bool k, std::vector<Definition>& d) { ok = k, got = d, calls++; }));
    CHECK(calls == 0 && g_queries.size() == 1 && g_queries.front().commands.size() == 4);
    answer();
    CHECK(calls == 1 && ok && got.size() == 5);
    if (got.size() == 5) {
        CHECK(got[0] && got[0]->id() == 1 && got[2] == got[0]);
        CHECK(!got[1] && !got[4]);
        CHECK(got[3] && got[3]->name() == "chair");
    }
    CHECK(store.find(1) == got[0] && store.cached() == 2);

    // Held, so cached: no Redis, and done runs before fetch returns.
    calls = 0;
    std::vector<Definition> again;
    CHECK(store.fetch({2, 1}, [&](bool k, std::vector<Definition>& d) { ok = k, again = d, calls++; }));
    CHECK(calls == 1 && ok && g_queries.empty() && again.size() == 2 && again[0] == got[3] && again[1] == got[0]);
    calls = 0;
    CHECK(store.fetch({}, [&](bool, std::vector<Definition>& d) { calls += int(d.empty()); }));
    CHECK(calls == 1);

    // Two fetches of an id nobody holds, answered in turn: both end up with the same copy.
    got.clear(), again.clear();
    std::vector<Definition> first, second;
    CHECK(store.fetch({2}, [&](bool, std::vector<Definition>& d) { first = d; }));
    CHECK(store.fetch({2}, [&](bool, std::vector<Definition>& d) { second = d; }));
    answer();
    answer();
    CHECK(first.size() == 1 && second.size() == 1 && first[0] && first[0] == second[0]);

    // Redis down: what was cached is still there, the rest is not, and ok is false.
    calls = 0;
    CHECK(store.fetch({2, 1}, [&](bool k, std::vector<Definition>& d) { ok = k, got = d, calls++; }));
    answer(false);
    CHECK(calls == 1 && !ok && got.size() == 2 && got[0] == first[0] && !got[1]);

    // A full queue refuses, without calling done.
    calls = 0;
    for (size_t i = 0; i < core::REDIS_MAX_QUEUED; i++) CHECK(store.fetch({int32_t(1000 + i)}, [](bool, auto&) {}));
    CHECK(!store.fetch({1}, [&](bool, auto&) { calls++; }));
    CHECK(calls == 0);
    while (!g_queries.empty()) answer(false);
}

}  // namespace

int main() {
    struct Test {
        const char* name;
        void (*fn)();
    };
    const Test tests[] = {
        {"definition_query", test_query},
        {"parse_a_definition", test_parse},
        {"read_as_arcturus_reads_items_base", test_arcturus_reading},
        {"malformed_definitions_are_refused", test_malformed},
        {"cache_holds_what_is_held", test_cache},
        {"fetch_from_redis", test_fetch},
    };
    for (const Test& t : tests) {
        const int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
