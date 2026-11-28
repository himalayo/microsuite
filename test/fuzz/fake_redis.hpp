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

// ---- the catalog's shop ----

// What scripts/load_catalog.py writes for a small catalog: a front page; Furni, with Chairs (offers of the catalog's furniture: one
// to buy, a limited edition, a bundle, a teleport, a badge, a bot) under it; a staff page; and Hidden, which is not visible. The
// answer to a catalog:* command, or nil for anything else. EVAL, which sells a limited edition, sells number 2.
inline Reply shop_reply(const Command& c) {
    static const std::map<std::string, std::string> PAGE = {
        {"layout", "default_3x3"}, {"min_rank", "1"}, {"visible", "1"}, {"enabled", "1"}, {"club_only", "0"}, {"header", "h"},
        {"teaser", "t"}, {"special", ""}, {"text1", "one"}, {"text2", ""}, {"details", ""}, {"text_teaser", ""}};
    static const std::string CHAIR = "2\t1\ts\t10\tchair_norja\tdefault\t0\t0";
    static const std::map<std::string, std::string> OFFERS = {
        {"1", "10\t3\tchair\t2\t0\t0\t1\t0\t0\t1\t1\t-1\t\t" + CHAIR},
        {"2", "11\t3\tltd\t5\t0\t0\t1\t3\t0\t0\t1\t-1\t\t" + CHAIR},
        {"3", "12\t3\tbundle\t4\t1\t5\t1\t0\t0\t0\t0\t-1\t\t" + CHAIR + "\t1\t2\ti\t1\tpost.it\tpostit\t0\t0"},
        {"4", "13\t3\tdoor\t1\t0\t0\t1\t0\t0\t0\t1\t9\t\t3\t1\ts\t3\tdoor\tteleport\t0\t0"},
        {"5", "14\t3\tbadge\t0\t0\t0\t1\t0\t0\t0\t0\t-1\t\t7\t1\tb\t0\tFUZ\tdefault\t0\t0"},
        {"6", "15\t3\tbot_generic\t25\t0\t0\t1\t0\t0\t0\t0\t-1\tfigure:hd-1\t4\t1\tr\t4\tbot_generic\tdefault\t0\t0"},
    };
    if (c.size() >= 2 && c[0] == "LRANGE" && c[1] == "catalog:index")
        return array({bulk("0\t1\t1\t1\t1\t0\t1\tfront_page\tFront Page\t\n0\t2\t1\t1\t1\t0\t2\tfurni\tFurni\t\n"
                           "1\t3\t1\t1\t1\t0\t3\tchairs\tChairs\t9\n"),
                      bulk("0\t4\t1\t1\t7\t0\t4\tstaff\tStaff\t\n0\t5\t0\t1\t1\t0\t5\thidden\tHidden\t\n1\t6\t1\t1\t1\t0\t6\tx\tX\t\n")});
    if (c.size() == 2 && c[0] == "LLEN") return integer(c[1] == "catalog:index" ? 2 : c[1] == "catalog:offers:3" ? 1 : 0);
    if (c.size() == 2 && c[0] == "HGETALL" && c[1].starts_with("catalog:page:")) {
        const std::string id = c[1].substr(13);
        if (id != "1" && id != "3" && id != "4") return array({});
        std::vector<Reply> items;
        for (const auto& [k, v] : PAGE) {
            items.push_back(bulk(k));
            items.push_back(bulk(k == "layout" && id == "1" ? "frontpage" : k == "min_rank" && id == "4" ? "7" : v));
        }
        return array(std::move(items));
    }
    if (c.size() >= 2 && c[0] == "LRANGE" && c[1] == "catalog:offers:3") {
        std::string lines;
        for (const auto& [_, line] : OFFERS) lines += line + "\n";
        return array({bulk(lines)});
    }
    if (c.size() >= 2 && c[0] == "LRANGE") return array({});
    if (c.size() == 2 && c[0] == "GET" && c[1] == "catalog:featured") return bulk("1\tPets\tp.png\t0\tpets\t-1\n2\tPage\tq.png\t1\t3\t5\n");
    if (c.size() >= 2 && c[0] == "HMGET" && c[1] == "catalog:sold") {
        std::vector<Reply> items;
        for (size_t i = 2; i < c.size(); i++) items.push_back(bulk("1"));
        return array(std::move(items));
    }
    if (c.size() == 4 && c[0] == "HMGET" && c[1] == "catalog:gifts") return array({bulk("3372,3373"), bulk("187")});
    if (c.size() == 3 && c[0] == "HGET" && c[1] == "catalog:offer") {
        // "<page>:<offer>": page 3's offers by their place, "-1:13" the door by its offer id, "4:10" on the staff page.
        const std::string& f = c[2];
        for (const auto& [_, line] : OFFERS) {
            const std::string id = line.substr(0, line.find('\t'));
            if (f == "3:" + id || (f == "-1:13" && id == "13")) return bulk("1\tdefault_3x3\t" + line);
            if (f == "4:" + id) return bulk("7\tdefault_3x3\t" + line);
        }
        return {};
    }
    if (!c.empty() && c[0] == "EVAL") return integer(2);
    return {};
}

// Answers the oldest query: [mode], mode % 4 is 0 Redis down, 1 the target's catalog (catalog(command) for each command), 2 a
// fuzzed_reply per command; 3 every query waiting the catalog's answer, and what those answers ask, until nothing waits (or 64
// rounds of it), so an input reaches deep into what a packet sets off without spelling out each answer. done runs on the game
// thread, as the real client posts it.
template <class Catalog>
void answer(Input& in, Catalog&& catalog) {
    const uint8_t mode = in.u8() % 4;  // read even when nothing waits, so the bytes after it mean the same either way
    if (mode == 3) {
        for (int round = 0; round < 64 && !g_queries.empty(); round++) {
            while (!g_queries.empty()) {
                Query q = std::move(g_queries.front());
                g_queries.pop_front();
                core::redis::Result r;
                r.ok = true;
                for (const Command& c : q.commands) r.replies.push_back(catalog(c));
                platform::post([r = std::move(r), done = std::move(q.done)]() mutable { done(r); });
            }
            fake::run_posted();
        }
        return;
    }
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
