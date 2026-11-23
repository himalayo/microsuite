// The furniture definitions (hotel/items/definitions.hpp): fetches through a DefinitionStore, answered by Redis whenever the
// input chooses, with the catalog's definitions or with whatever the input makes up, while holders come and go, so a definition
// can drop out of the cache while a fetch for it waits. Redis is test/fuzz/fake_redis.hpp's (the "fuzz: own redis" line below).
//
// Each operation: [op] then
//   op % 4 == 0  a fetch: [uint8 n % 8] then n ids, each [uint8 b]: b % 12 when b < 240, else [int32]; what it gets is held
//   op % 4 == 1  the oldest Redis query is answered: [mode], as fuzz::answer
//   op % 4 == 2  a holder lets go: [uint8 which]
//   op % 4 == 3  a reply parsed on its own: [int32 id][made_up], then cached and held when it is a definition
// Checked: every fetch's done runs once, with a definition per id asked for, each one for its id and the copy the cache holds; a
// parsed definition has a height, a lower-case interaction and shorts that fit; and once nothing holds them, nothing is cached.
//
// FUZZ_TRACE=1 prints what each fetch got and each parse made: build-fuzz/items_fuzz test/fuzz/seeds/items_fuzz/fetch.
//
// fuzz: own redis
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fake_redis.hpp"
#include "fuzz.hpp"
#include "hotel/items/definitions.hpp"

using fuzz::Command;
using fuzz::Reply;
using hotel::items::Definition;
using hotel::items::FIELDS;

namespace {

using Row = std::map<std::string, std::string>;

Row row(std::string name) {
    return {{"sprite_id", "10"},       {"public_name", name},       {"item_name", name},         {"type", "s"},
            {"width", "1"},            {"length", "1"},             {"stack_height", "1.00"},    {"allow_stack", "1"},
            {"allow_sit", "0"},        {"allow_lay", "0"},          {"allow_walk", "0"},         {"allow_gift", "1"},
            {"allow_trade", "1"},      {"allow_recycle", "0"},      {"allow_marketplace_sell", "1"},
            {"allow_inventory_stack", "1"}, {"interaction_type", "default"}, {"interaction_modes_count", "2"},
            {"vending_ids", "0"},      {"multiheight", ""},         {"customparams", ""},        {"effect_id_male", "0"},
            {"effect_id_female", "0"}, {"clothing_on_walk", ""}};
}

Row with(Row r, std::initializer_list<std::pair<const char*, const char*>> changes) {
    for (const auto& [k, v] : changes) r[k] = v;
    return r;
}

// The catalog, as scripts/load_furniture.py writes items_base: furni:1 to furni:7, but furni:6, with the values the base database
// has that Arcturus reads in its own way, and one Arcturus could not load (furni:5).
const std::map<std::string, Row>& catalog() {
    static const std::map<std::string, Row> c = {
        {"furni:1", with(row("post.it"), {{"type", "i"}, {"width", "0"}, {"length", "0"}, {"interaction_type", "postit"}})},
        {"furni:2", with(row("chair_norja"), {{"allow_sit", "2"}, {"stack_height", "0.00"}, {"interaction_type", "Default"}})},
        {"furni:3", with(row("hc_dsk"), {{"multiheight", "1.0;0.75;0.5;0.25;0.1"}, {"interaction_type", "multiheight"}})},
        {"furni:4", with(row("fridge"), {{"vending_ids", "4; 19,"}, {"interaction_type", "vendingmachine"}, {"type", ""}})},
        {"furni:5", with(row("broken"), {{"width", "40000"}})},
        {"furni:7", with(row("diamond_painting2"), {{"type", "2"}, {"interaction_modes_count", "20000"}})},
    };
    return c;
}

Reply catalog_reply(const Command& c) {
    if (c.size() < 2 || c[0] != "HMGET") return {};
    const auto it = catalog().find(c[1]);
    std::vector<Reply> items;
    for (size_t i = 2; i < c.size(); i++) {
        if (it == catalog().end()) {
            items.emplace_back();
            continue;
        }
        const auto f = it->second.find(c[i]);
        items.push_back(f == it->second.end() ? Reply{} : fuzz::bulk(f->second));
    }
    return fuzz::array(std::move(items));
}

// A reply to definition_query, field by field: [uint8 base] picks the catalog's row to start from (base % 8, past the last none),
// then for each field [uint8 k], by k % 4: the row's value, a bulk [uint8 n][n bytes], a fuzz::fuzzed_reply, or nil.
Reply made_up(fuzz::Input& in) {
    const uint8_t base = in.u8() % 8;
    auto it = catalog().begin();
    for (uint8_t i = 0; i < base && it != catalog().end(); i++) ++it;
    std::vector<Reply> items;
    for (std::string_view f : FIELDS) {
        switch (in.u8() % 4) {
            case 0: {
                const bool have = it != catalog().end() && it->second.count(std::string(f));
                items.push_back(have ? fuzz::bulk(it->second.at(std::string(f))) : Reply{});
                break;
            }
            case 1: items.push_back(fuzz::bulk(std::string(in.bytes(in.u8())))); break;
            case 2: items.push_back(fuzz::fuzzed_reply(in)); break;
            case 3: items.emplace_back(); break;
        }
    }
    return fuzz::array(std::move(items));
}

void check(const Definition& d) {
    if (!d) return;
    if (d->height() == 0) __builtin_trap();
    for (char ch : d->interaction())
        if (ch >= 'A' && ch <= 'Z') __builtin_trap();
    for (int32_t v : {d->width(), d->length(), d->state_count(), d->effect_male(), d->effect_female()})
        if (v < -32768 || v > 32767) __builtin_trap();
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    static const bool trace = std::getenv("FUZZ_TRACE") != nullptr;
    auto store = std::make_unique<hotel::items::DefinitionStore>();
    std::vector<std::vector<Definition>> held;
    size_t asked = 0, answered = 0;

    fuzz::Input in(data, size);
    while (!in.empty()) {
        switch (in.u8() % 4) {
            case 0: {
                std::vector<int32_t> ids(in.u8() % 8);
                for (int32_t& id : ids) {
                    const uint8_t b = in.u8();
                    id = b < 240 ? b % 12 : in.i32();
                }
                auto done = [&store, &held, &answered, ids](bool, std::vector<Definition>& got) {
                    answered++;
                    if (got.size() != ids.size()) __builtin_trap();
                    for (size_t i = 0; i < ids.size(); i++) {
                        if (!got[i]) continue;
                        if (got[i]->id() != ids[i] || store->find(ids[i]) != got[i]) __builtin_trap();
                        check(got[i]);
                    }
                    held.push_back(got);
                    if (trace) {
                        std::fprintf(stderr, "fetched:");
                        for (size_t i = 0; i < ids.size(); i++)
                            std::fprintf(stderr, " %d=%s", ids[i], got[i] ? got[i]->name().c_str() : "-");
                        std::fprintf(stderr, ", %zu cached\n", store->cached());
                    }
                };
                if (store->fetch(ids, done)) asked++;
                break;
            }
            case 1:
                fuzz::answer(in, catalog_reply);
                break;
            case 2:
                if (!held.empty()) held.erase(held.begin() + in.u8() % held.size());
                break;
            case 3: {
                const int32_t id = in.i32();
                const Reply reply = made_up(in);
                Definition d = hotel::items::ItemDefinition::parse(id, reply);
                if (d && (d->id() != id || hotel::items::ItemDefinition::is_unknown(reply))) __builtin_trap();
                check(d);
                if (trace) std::fprintf(stderr, "parsed %d: %s\n", id, d ? d->name().c_str() : "refused");
                if (d) held.push_back({store->cache(d)});
                break;
            }
        }
        fake::run_posted();
    }

    fuzz::answer_all_down();
    fake::run_posted();
    if (answered != asked) __builtin_trap();
    held.clear();
    if (store->cached() != 0) __builtin_trap();
    return 0;
}
