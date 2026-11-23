// A Redis for the fuzz targets that have the line "// fuzz: own redis": it defines core::redis::start and query, so the target is
// linked without core/redis.cpp (scripts/fuzz.sh, scripts/host_test.sh), and is included by that target only. A query waits, in
// order, as with the real client, up to REDIS_MAX_QUEUED of them; the input answers the oldest when it chooses (answer), so
// whatever asked may be gone, or have changed, by the time the answer comes.
#pragma once

#include <cstdint>
#include <deque>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/config.hpp"
#include "core/redis.hpp"
#include "fuzz.hpp"
#include "platform/platform.hpp"

namespace fuzz {

using core::redis::Command;
using core::resp::Reply;

struct Query {
    std::vector<Command> commands;
    core::redis::Done done;
};
inline std::deque<Query> g_queries;

inline Reply bulk(std::string s) {
    Reply r;
    r.type = Reply::Type::Bulk;
    r.str = std::move(s);
    return r;
}

inline Reply integer(int64_t v) {
    Reply r;
    r.type = Reply::Type::Integer;
    r.integer = v;
    return r;
}

inline Reply array(std::vector<Reply> items) {
    Reply r;
    r.type = Reply::Type::Array;
    r.items = std::move(items);
    return r;
}

// [type] then, by type % 6: nil; status, error or bulk [uint8 n][n bytes]; integer [int32]; array [uint8 count % 8][items], nested
// at most twice. A bulk may be what a parser is handed whole: a heightmap, a room category, an achievement.
inline Reply fuzzed_reply(Input& in, int depth = 0) {
    Reply r;
    switch (in.u8() % 6) {
        case 0: break;
        case 1: r.type = Reply::Type::Status; r.str = in.bytes(in.u8()); break;
        case 2: r.type = Reply::Type::Error; r.str = in.bytes(in.u8()); break;
        case 3: r = integer(in.i32()); break;
        case 4: r = bulk(std::string(in.bytes(in.u8()))); break;
        case 5: {
            r.type = Reply::Type::Array;
            const int n = in.u8() % 8;
            for (int i = 0; i < n && depth < 2; i++) r.items.push_back(fuzzed_reply(in, depth + 1));
            break;
        }
    }
    return r;
}

// ---- furniture ----

using FurniRow = std::map<std::string, std::string>;

inline FurniRow furni_row(std::string name) {
    return {{"sprite_id", "10"},       {"public_name", name},       {"item_name", name},         {"type", "s"},
            {"width", "1"},            {"length", "1"},             {"stack_height", "1.00"},    {"allow_stack", "1"},
            {"allow_sit", "0"},        {"allow_lay", "0"},          {"allow_walk", "0"},         {"allow_gift", "1"},
            {"allow_trade", "1"},      {"allow_recycle", "0"},      {"allow_marketplace_sell", "1"},
            {"allow_inventory_stack", "1"}, {"interaction_type", "default"}, {"interaction_modes_count", "2"},
            {"vending_ids", "0"},      {"multiheight", ""},         {"customparams", ""},        {"effect_id_male", "0"},
            {"effect_id_female", "0"}, {"clothing_on_walk", ""}};
}

inline FurniRow with(FurniRow r, std::initializer_list<std::pair<const char*, const char*>> changes) {
    for (const auto& [k, v] : changes) r[k] = v;
    return r;
}

// The furniture, as scripts/load_furniture.py writes items_base: furni:1 to furni:7, but furni:6, with the values the base
// database has that Arcturus reads in its own way, and one Arcturus could not load (furni:5).
inline const std::map<std::string, FurniRow>& furni_catalog() {
    static const std::map<std::string, FurniRow> c = {
        {"furni:1", with(furni_row("post.it"), {{"type", "i"}, {"width", "0"}, {"length", "0"}, {"interaction_type", "postit"}})},
        {"furni:2", with(furni_row("chair_norja"), {{"allow_sit", "2"}, {"stack_height", "0.00"}, {"interaction_type", "Default"}})},
        {"furni:3", with(furni_row("hc_dsk"), {{"multiheight", "1.0;0.75;0.5;0.25;0.1"}, {"interaction_type", "multiheight"}})},
        {"furni:4", with(furni_row("fridge"), {{"vending_ids", "4; 19,"}, {"interaction_type", "vendingmachine"}, {"type", ""}})},
        {"furni:5", with(furni_row("broken"), {{"width", "40000"}})},
        {"furni:7", with(furni_row("diamond_painting2"), {{"type", "2"}, {"interaction_modes_count", "20000"}})},
    };
    return c;
}

// The answer to definition_query (HMGET furni:<id> ...) from furni_catalog; nil for anything else.
inline Reply furni_reply(const Command& c) {
    if (c.size() < 2 || c[0] != "HMGET") return {};
    const auto it = furni_catalog().find(c[1]);
    std::vector<Reply> items;
    for (size_t i = 2; i < c.size(); i++) {
        if (it == furni_catalog().end()) {
            items.emplace_back();
            continue;
        }
        const auto f = it->second.find(c[i]);
        items.push_back(f == it->second.end() ? Reply{} : bulk(f->second));
    }
    return array(std::move(items));
}

// Answers the oldest query: [mode], mode % 3 is 0 Redis down, 1 the target's catalog (catalog(command) for each command), 2 a
// fuzzed_reply per command. done runs on the game thread, as the real client posts it.
template <class Catalog>
void answer(Input& in, Catalog&& catalog) {
    const uint8_t mode = in.u8() % 3;  // read even when nothing waits, so the bytes after it mean the same either way
    if (g_queries.empty()) return;
    Query q = std::move(g_queries.front());
    g_queries.pop_front();
    core::redis::Result r;
    r.ok = mode != 0;
    if (r.ok)
        for (const Command& c : q.commands) r.replies.push_back(mode == 1 ? catalog(c) : fuzzed_reply(in));
    platform::post([r = std::move(r), done = std::move(q.done)]() mutable { done(r); });
}

// Whatever is still waiting: Redis down, so every done has run before what it holds goes.
inline void answer_all_down() {
    while (!g_queries.empty()) {
        Query q = std::move(g_queries.front());
        g_queries.pop_front();
        platform::post([done = std::move(q.done)] {
            core::redis::Result r;
            done(r);
        });
    }
}

}  // namespace fuzz

namespace core::redis {
void start(Config) {}
bool query(std::vector<Command> commands, Done done) {
    if (fuzz::g_queries.size() >= REDIS_MAX_QUEUED) return false;
    fuzz::g_queries.push_back({std::move(commands), std::move(done)});
    return true;
}
}  // namespace core::redis
