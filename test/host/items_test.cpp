// host_test: link hotel_core, own redis
// Host tests for the furniture definitions (hotel/items/definitions.hpp): reading furni:<id> as Arcturus reads an items_base row,
// and the DefinitionStore's cache and fetches; and the room's tile index (RoomItems::TileIndex) against a walk through every item. Redis is fake_redis.hpp's: each query waits until the test answers it. Run with
// scripts/host_test.sh.
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "core/config.hpp"
#include "core/redis.hpp"
#include "fake_platform.hpp"
#include "fake_redis.hpp"
#include "hotel/items/definitions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/rooms.hpp"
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

using fake_redis::post_it;
using fake_redis::with;
using Row = fake_redis::Hash;

Reply reply_of(const Row& row) { return fake_redis::definition_reply(row); }

Definition parse(const Row& row, int32_t id = 1) { return ItemDefinition::parse(id, reply_of(row)); }

auto& g_queries = fake_redis::queries;
auto& g_redis = fake_redis::hashes;
void answer(bool up = true) { fake_redis::answer(up); }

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

// The tile queries as they were before the tile index: a walk through every item in the room.
const hotel::RoomItem* walked_top(const hotel::Room& room, int32_t x, int32_t y) {
    const hotel::RoomItem* top = nullptr;
    for (const hotel::RoomItem& item : room.items) {
        if (!item.on_floor() || !hotel::item_rect(item).covers(x, y)) continue;
        if (top && top->z + hotel::item_height(*top) > item.z + hotel::item_height(item)) continue;
        top = &item;
    }
    return top;
}

hotel::TileState walked_state(const hotel::Room& room, int32_t x, int32_t y) {
    hotel::TileState result = hotel::TileState::Open;
    const hotel::RoomItem* tallest = nullptr;
    for (const hotel::RoomItem& item : room.items) {
        if (!item.on_floor() || !hotel::item_rect(item).covers(x, y)) continue;
        if (item.definition->allow_lay()) return hotel::TileState::Lay;
        if (tallest && tallest->z + hotel::item_height(*tallest) > item.z + hotel::item_height(item)) continue;
        result = hotel::item_walkable(item) ? hotel::TileState::Open : hotel::TileState::Blocked;
        if (item.definition->allow_sit()) result = hotel::TileState::Sit;
        tallest = &item;
    }
    return result;
}

const hotel::RoomItem* walked_chair(const hotel::Room& room, int32_t x, int32_t y) {
    const hotel::RoomItem* tallest = nullptr;
    for (const hotel::RoomItem& item : room.items) {
        if (!item.on_floor() || !item.definition->allow_sit() || !hotel::item_rect(item).covers(x, y)) continue;
        if (tallest && tallest->z + hotel::item_height(*tallest) > item.z + hotel::item_height(item)) continue;
        tallest = &item;
    }
    return tallest;
}

// Furniture of every size, placed, moved, turned, picked up, unloaded and loaded again, partly off the map and on two maps: after
// each change the tile index holds, and the queries answer as the walk does, ties included.
void test_tile_index() {
    std::vector<Definition> defs;
    int32_t def_id = 100;
    for (const char* w : {"1", "2", "3"})
        for (const char* l : {"1", "2"})
            for (const char* sit : {"0", "1"})
                for (const char* lay : {"0", "1"})
                    for (const char* walk : {"0", "1"}) {
                        Row r = with(with(with(with(with(fake_redis::chair_norja(), "width", w), "length", l), "allow_sit", sit), "allow_lay", lay),
                                     "allow_walk", walk);
                        if (Definition d = parse(with(r, "stack_height", std::to_string(def_id % 3)), def_id++)) defs.push_back(d);
                    }
    defs.push_back(parse(post_it(), def_id++));  // a wall item: never on a tile
    CHECK(defs.size() == 49);
    auto big = hotel::RoomModel::parse("big", "0|0|2|0|000000x0\r\n00000000\r\n0x000000\r\n00000000\r\n00000000\r\n000000x0");
    auto small = hotel::RoomModel::parse("small", "0|0|2|0|0000\r\n0000\r\n00x0");
    CHECK(big && small);
    if (!big || !small || defs.size() != 49) return;
    hotel::Room room;
    room.model_data = big;
    std::mt19937 rng(7);
    const auto below = [&rng](int32_t n) { return int32_t(rng() % uint32_t(n)); };
    int32_t next_id = 1;
    bool unloaded = false;
    int mismatches = 0;
    for (int step = 0; step < 600; step++) {
        switch (below(10)) {
            case 0: case 1: case 2: {
                hotel::RoomItem item{.id = next_id++, .definition_id = 0, .definition = unloaded ? nullptr : defs[size_t(below(49))],
                                     .x = below(12) - 2, .y = below(10) - 2, .z = double(below(4)) / 2, .rotation = below(8)};
                item.definition_id = item.definition ? item.definition->id() : 0;
                room.items.push_back(std::move(item));
                break;
            }
            case 3: case 4: case 5:
                if (!room.items.empty()) {
                    hotel::RoomItem& item = room.items[size_t(below(int32_t(room.items.size())))];
                    item.x = below(12) - 2, item.y = below(10) - 2, item.rotation = below(8);
                    room.items.moved();
                }
                break;
            case 6:
                if (!room.items.empty()) room.items.erase(room.items[size_t(below(int32_t(room.items.size())))].id);
                break;
            case 7:  // unloaded and loaded again: no definitions, then each its own
                unloaded = !unloaded;
                for (hotel::RoomItem& item : room.items)
                    item.definition = unloaded ? nullptr : defs[size_t(item.id % 49)];
                room.items.moved();
                break;
            case 8: room.model_data = room.model_data == big ? small : big; break;
            default: room.model_data = big; break;  // given back, and the same again: the index found for it stands
        }
        CHECK(hotel::tile_index_holds(room));
        for (int32_t y = -1; y < 8; y++)
            for (int32_t x = -1; x < 10; x++) {
                if (hotel::top_item_at(room, x, y) != walked_top(room, x, y)) mismatches++;
                if (hotel::tallest_chair_at(room, x, y) != walked_chair(room, x, y)) mismatches++;
                if (!hotel::on_map(room, x, y)) continue;
                const hotel::TileState state = hotel::tile_state(room, x, y);  // Invalid off the tiles, before any item is looked at
                if (state != hotel::TileState::Invalid && state != walked_state(room, x, y)) mismatches++;
            }
    }
    CHECK(mismatches == 0);
    CHECK(room.items.size() > 20);  // the room filled up along the way
}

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
        {"tile_index_against_a_walk", test_tile_index},
    };
    for (const Test& t : tests) {
        const int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
