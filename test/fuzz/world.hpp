// The world hotel_fuzz starts in, and what persist_fuzz reads a saved hotel with: a saved hotel (world.inc's SAVED, written by
// make_seeds.py from its description there), loaded through hotel/persist as a real hotel loads at start; the furniture definitions
// its items have; and the catalog data its modules read from Redis, as scripts/load_*.py write it.
//
// The world has Alice (1, a member, who owns room 1 and the rest), Bob (2, a member) and Carol (3, an Administrator); in Alice's
// room, furniture of every kind the hotel tells apart and a stack of wired, pets and a bot; a group with a forum; a ticket; and an
// offer on the marketplace. Alice and Carol are friends, and Carol has asked Bob.
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/redis.hpp"
#include "core/resp.hpp"
#include "hotel/hotel.hpp"
#include "hotel/persist/persist.hpp"
#include "hotel/rooms/furniture.hpp"
#include "platform/platform.hpp"

namespace fuzz::world {

struct Furni {
    int32_t id;
    const char* name;
    std::vector<std::pair<const char*, const char*>> changes;
};

struct Entry {
    const char* kind;  // "hash" or "list"
    const char* key;
    const char* field;  // a hash's; a list's entries are its lines, in order
    const char* value;
};

#include "world.inc"

using core::resp::Reply;

inline Reply reply(Reply::Type type, std::string str = {}) {
    Reply r;
    r.type = type;
    r.str = std::move(str);
    return r;
}

// The load's replies, from text: cut at 0x00 into n replies, each at '\n' into its items (bulk strings); those not there are empty.
inline std::vector<Reply> saved_replies(std::string_view text, size_t n) {
    std::vector<Reply> out(n, reply(Reply::Type::Array));
    size_t i = 0;
    for (size_t at = 0; i < out.size() && at <= text.size(); i++) {
        size_t end = text.find('\0', at);
        if (end == std::string_view::npos) end = text.size();
        const std::string_view part = text.substr(at, end - at);
        for (size_t p = 0; !part.empty() && p <= part.size();) {
            size_t nl = part.find('\n', p);
            if (nl == std::string_view::npos) nl = part.size();
            out[i].items.push_back(reply(Reply::Type::Bulk, std::string(part.substr(p, nl - p))));
            p = nl + 1;
        }
        at = end + 1;
    }
    return out;
}

inline bool is_load(const std::vector<core::redis::Command>& commands) {
    for (const core::redis::Command& c : commands)
        if (c.empty() || (c[0] != "HGETALL" && c[0] != "ZRANGE")) return false;
    return !commands.empty();
}

// A saver's transaction (MULTI, its writes, EXEC) as Redis takes it: QUEUED for each, then an OK for each in EXEC's reply. Null when
// the commands are not one.
inline std::unique_ptr<std::vector<Reply>> committed(const std::vector<core::redis::Command>& commands) {
    if (commands.size() < 2 || commands.front().empty() || commands.front()[0] != "MULTI" || commands.back().empty() ||
        commands.back()[0] != "EXEC")
        return nullptr;
    auto replies = std::make_unique<std::vector<Reply>>(commands.size() - 1, reply(Reply::Type::Status, "QUEUED"));
    Reply exec = reply(Reply::Type::Array);
    for (size_t i = 1; i + 1 < commands.size(); i++) {
        Reply one = reply(Reply::Type::Integer);
        one.integer = 1;
        exec.items.push_back(std::move(one));
    }
    replies->push_back(std::move(exec));
    return replies;
}

// The world's catalog data, by key.
struct Catalog {
    std::map<std::string, std::map<std::string, std::string>> hashes;
    std::map<std::string, std::vector<std::string>> lists;
};
inline const Catalog& catalog() {
    static const Catalog c = [] {
        Catalog c;
        for (const Entry& e : REDIS) {
            if (std::string_view(e.kind) == "hash") c.hashes[e.key][e.field] = e.value;
            else c.lists[e.key].push_back(e.value);
        }
        return c;
    }();
    return c;
}

// What the world's Redis answers to one command of the catalog's (reads of a hash or a list it has); nullptr when it has no such key,
// so the target can answer from what it has besides.
inline std::unique_ptr<Reply> catalog_reply(const core::redis::Command& c) {
    if (c.size() < 2) return nullptr;
    const Catalog& w = catalog();
    if (const auto h = w.hashes.find(c[1]); h != w.hashes.end()) {
        const auto field = [&](const std::string& name) {
            const auto f = h->second.find(name);
            return f == h->second.end() ? Reply{} : reply(Reply::Type::Bulk, f->second);
        };
        auto r = std::make_unique<Reply>();
        if (c[0] == "HGET" && c.size() == 3) *r = field(c[2]);
        else if (c[0] == "HEXISTS" && c.size() == 3) r->type = Reply::Type::Integer, r->integer = h->second.count(c[2]);
        else if (c[0] == "HMGET") {
            r->type = Reply::Type::Array;
            for (size_t i = 2; i < c.size(); i++) r->items.push_back(field(c[i]));
        } else if (c[0] == "HGETALL" && c.size() == 2) {
            r->type = Reply::Type::Array;
            for (const auto& [k, v] : h->second) {
                r->items.push_back(reply(Reply::Type::Bulk, k));
                r->items.push_back(reply(Reply::Type::Bulk, v));
            }
        } else {
            return nullptr;
        }
        return r;
    }
    if (const auto l = w.lists.find(c[1]); l != w.lists.end()) {
        auto r = std::make_unique<Reply>();
        if (c[0] == "LRANGE") {  // each line an element; the whole list, whatever the range
            r->type = Reply::Type::Array;
            for (const std::string& line : l->second) r->items.push_back(reply(Reply::Type::Bulk, line));
        } else if (c[0] == "LLEN") {
            r->type = Reply::Type::Integer;
            r->integer = int64_t(l->second.size());
        } else {
            return nullptr;
        }
        return r;
    }
    return nullptr;
}

// The world's furniture definition furni:<id>, as changes to a furni_row; nullptr when it is none of the world's.
inline const Furni* furniture(std::string_view key) {
    if (!key.starts_with("furni:")) return nullptr;
    for (const Furni& f : FURNITURE)
        if (key.substr(6) == std::to_string(f.id)) return &f;
    return nullptr;
}

// A user read once and written again reads back the same: to_json(from_json(x)) settles at once. records is a hotel whose listeners
// write and read each part of a record. The username is the store's, not read from the JSON: the copy is made in a store, under
// the same name.
inline void user_settles(hotel::Hotel& records, const hotel::User& u) {
    const std::string once = hotel::persist::user_to_json(records, u);
    hotel::UserStore store;
    hotel::User* again = store.restore(1, u.username().empty() ? "x" : u.username());
    if (!again || !hotel::persist::user_from_json(records, once, *again)) __builtin_trap();
    std::string twice = hotel::persist::user_to_json(records, *again);
    if (u.username().empty()) twice = hotel::persist::user_to_json(records, u);  // nothing to compare the name with
    if (twice != once) __builtin_trap();
}

inline void room_settles(hotel::Hotel& records, const hotel::Room& r) {
    const std::string once = hotel::persist::room_to_json(records, r);
    hotel::Room again;
    if (!hotel::persist::room_from_json(records, once, again) || hotel::persist::room_to_json(records, again) != once) __builtin_trap();
}

// The hotel's indexes hold what a walk through everything finds: each room's items by id and over each tile, its user count and the
// users loading it, the rooms by owner, the pets by owner and room, and the users by name. Anything else stops the run.
inline void indexes_hold(hotel::Hotel& h) {
    for (hotel::Room& r : h.rooms.all()) {
        if (!hotel::tile_index_holds(r)) __builtin_trap();
        for (const hotel::RoomItem& item : r.items)
            if (r.items.find(item.id) != &item) __builtin_trap();
        int32_t users = 0;
        for (const hotel::RoomUnit& u : r.units) users += u.is_user();
        if (users != r.user_count()) __builtin_trap();
        std::vector<int32_t> loading;
        for (const hotel::User& u : h.users)
            if (u.room_state.loading_room == r.id) loading.push_back(u.id);
        std::vector<int32_t> listed = r.loading;
        std::ranges::sort(loading);
        std::ranges::sort(listed);
        if (loading != listed) __builtin_trap();
        const std::vector<hotel::Room*> owned = h.rooms.rooms_of(r.owner_id);
        if (std::ranges::find(owned, &r) == owned.end()) __builtin_trap();
    }
    if (!h.pets.store.indexes_hold()) __builtin_trap();
    for (hotel::User& u : h.users)
        if (h.users.find_by_username(u.username()) != &u) __builtin_trap();
}

// A Saver's query for a hotel loaded from the world: the load answered from SAVED, every write taken. Answers are posted, as the
// real client's are. Anything else is not a query a Saver sends: it stops the run.
inline bool saved_query(std::vector<core::redis::Command> commands, core::redis::Done done) {
    core::redis::Result r;
    r.ok = true;
    if (is_load(commands)) r.replies = saved_replies(SAVED, commands.size());
    else if (auto replies = committed(commands)) r.replies = std::move(*replies);
    else __builtin_trap();
    platform::post([r = std::move(r), done = std::move(done)]() mutable { done(r); });
    return true;
}

}  // namespace fuzz::world
