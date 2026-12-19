// A Redis for the host tests whose first line is "// host_test: link hotel_core, own redis": it defines core::redis::start and
// query, so the test is linked without core/redis.cpp (scripts/host_test.sh), and is included by that test only. Each query waits
// until the test answers it, from a map of keys to hashes, or as Redis down. Also the furniture rows the tests use, as
// scripts/load_furniture.py writes items_base.
#pragma once

#include <algorithm>
#include <deque>
#include <functional>
#include <iterator>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/config.hpp"
#include "core/redis.hpp"
#include "fake_platform.hpp"
#include "hotel/items/definitions.hpp"
#include "platform/platform.hpp"

namespace fake_redis {

using core::redis::Command;
using core::resp::Reply;
using Hash = std::map<std::string, std::string>;

struct Query {
    std::vector<Command> commands;
    core::redis::Done done;
};
inline std::deque<Query> queries;
inline std::map<std::string, Hash> hashes;  // key -> its hash
inline std::map<std::string, std::vector<std::string>> lists;  // key -> its list, for LRANGE
inline std::map<std::string, std::string> strings;              // key -> its string, for GET
inline std::function<Reply(const Command&)> other;               // anything else (EVAL, ...), when set

inline Reply bulk(const std::string& s) {
    Reply r;
    r.type = Reply::Type::Bulk;
    r.str = s;
    return r;
}

// HMGET's reply: the hash's values for the fields asked for, nil where it has none.
inline Reply hmget(const Hash& h, std::span<const std::string> fields) {
    Reply r;
    r.type = Reply::Type::Array;
    for (const std::string& f : fields) {
        const auto it = h.find(f);
        r.items.push_back(it == h.end() ? Reply{} : bulk(it->second));
    }
    return r;
}

// definition_query's reply for the row.
inline Reply definition_reply(const Hash& row) {
    std::vector<std::string> fields(hotel::items::FIELDS.begin(), hotel::items::FIELDS.end());
    return hmget(row, fields);
}

inline Reply integer(int64_t v) {
    Reply r;
    r.type = Reply::Type::Integer;
    r.integer = v;
    return r;
}

// HSCAN key cursor COUNT n over the hash's fields in order: the cursor is where the next batch starts, "0" after the last. With
// hscan_repeats, each batch after the first begins with the last field of the batch before, as Redis may give a field twice.
inline bool hscan_repeats = false;
inline Reply hscan(const std::string& key, size_t cursor, size_t count) {
    Reply r;
    r.type = Reply::Type::Array;
    Reply fields;
    fields.type = Reply::Type::Array;
    const auto it = hashes.find(key);
    const size_t size = it == hashes.end() ? 0 : it->second.size();
    const size_t from = cursor > 0 && hscan_repeats ? cursor - 1 : cursor;
    const size_t to = std::min(size, cursor + std::max<size_t>(count, 1));
    if (it != hashes.end()) {
        auto f = std::next(it->second.begin(), long(std::min(from, size)));
        for (size_t i = from; i < to; i++, ++f) fields.items.push_back(bulk(f->first)), fields.items.push_back(bulk(f->second));
    }
    r.items.push_back(bulk(to >= size ? "0" : std::to_string(to)));
    r.items.push_back(std::move(fields));
    return r;
}

// What hashes, lists and strings answer to one command: HMGET, HGET, HGETALL, LRANGE (the whole list) and GET; other's answer, or
// nil, for anything else.
inline Reply reply_to(const Command& c) {
    if (c[0] == "LRANGE" && c.size() >= 2) {
        Reply r;
        r.type = Reply::Type::Array;
        if (const auto l = lists.find(c[1]); l != lists.end())
            for (const std::string& v : l->second) r.items.push_back(bulk(v));
        return r;
    }
    if (c[0] == "GET" && c.size() == 2) {
        const auto v = strings.find(c[1]);
        return v == strings.end() ? Reply{} : bulk(v->second);
    }
    if (c[0] == "HSCAN" && c.size() == 5 && c[3] == "COUNT") return hscan(c[1], std::stoul(c[2]), std::stoul(c[4]));
    if (c[0] != "HMGET" && c[0] != "HGET" && c[0] != "HGETALL") return other ? other(c) : Reply{};
    const auto it = c.size() >= 2 ? hashes.find(c[1]) : hashes.end();
    const Hash none;
    const Hash& h = it == hashes.end() ? none : it->second;
    if (c[0] == "HMGET") return hmget(h, std::span<const std::string>(c).subspan(2));
    if (c[0] == "HGET" && c.size() == 3) {
        const auto f = h.find(c[2]);
        return f == h.end() ? Reply{} : bulk(f->second);
    }
    if (c[0] == "HGETALL") {
        Reply r;
        r.type = Reply::Type::Array;
        for (const auto& [k, v] : h) r.items.push_back(bulk(k)), r.items.push_back(bulk(v));
        return r;
    }
    return {};
}

// Answers the oldest query, from hashes or as Redis down; done runs with the posted work, which runs here.
inline void answer(bool up = true) {
    Query q = std::move(queries.front());
    queries.pop_front();
    core::redis::Result r;
    r.ok = up;
    if (up)
        for (const auto& c : q.commands) r.replies.push_back(reply_to(c));
    platform::post([r = std::move(r), done = std::move(q.done)]() mutable { done(r); });
    fake::run_posted();
}

inline void answer_all(bool up = true) {
    while (!queries.empty()) answer(up);
}

// items_base row 1 of the base database, post.it, as scripts/load_furniture.py writes it; with() changes it.
inline Hash post_it() {
    return {{"sprite_id", "1"},       {"public_name", "post.it"}, {"item_name", "post.it"}, {"type", "i"},
            {"width", "0"},           {"length", "0"},            {"stack_height", "1.00"}, {"allow_stack", "1"},
            {"allow_sit", "0"},       {"allow_lay", "0"},         {"allow_walk", "0"},      {"allow_gift", "0"},
            {"allow_trade", "0"},     {"allow_recycle", "0"},     {"allow_marketplace_sell", "1"},
            {"allow_inventory_stack", "1"}, {"interaction_type", "postit"}, {"interaction_modes_count", "1"},
            {"vending_ids", "0"},     {"multiheight", ""},        {"customparams", ""},     {"effect_id_male", "0"},
            {"effect_id_female", "0"}, {"clothing_on_walk", ""}};
}

// items_base row 30, chair_norja: a floor item.
inline Hash chair_norja() {
    Hash h = post_it();
    for (const auto& [k, v] : Hash{{"sprite_id", "30"}, {"public_name", "Beige Chair"}, {"item_name", "chair_norja"}, {"type", "s"},
                                   {"width", "1"}, {"length", "1"}, {"allow_sit", "1"}, {"allow_gift", "1"}, {"allow_trade", "1"},
                                   {"allow_marketplace_sell", "0"}, {"interaction_type", "default"}, {"interaction_modes_count", "2"}})
        h[k] = v;
    return h;
}

inline Hash with(Hash row, const std::string& field, const std::string& value) {
    row[field] = value;
    return row;
}

}  // namespace fake_redis

namespace core::redis {
void start(Config) {}
bool query(std::vector<Command> commands, Done done) {
    if (fake_redis::queries.size() >= REDIS_MAX_QUEUED) return false;
    fake_redis::queries.push_back({std::move(commands), std::move(done)});
    return true;
}
}  // namespace core::redis
