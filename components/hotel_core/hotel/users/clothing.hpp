// Clothing definitions live in Redis, loaded from the database's catalog_clothing by scripts/load_clothing.py:
//   clothing:<id>        hash {name, setid}   setid is a comma-separated list of figure set ids, as in the database
//   clothing:by_name     hash name -> id
#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/redis.hpp"
#include "core/resp.hpp"

namespace hotel {

struct Hotel;
struct User;

inline std::string clothing_key(int32_t clothing_id) { return "clothing:" + std::to_string(clothing_id); }

// The command for one clothing definition: its reply is [name, setid], both nil when the id is unknown.
inline core::redis::Command clothing_query(int32_t clothing_id) { return {"HMGET", clothing_key(clothing_id), "name", "setid"}; }

// Adds one definition, from clothing_query's reply, to the lists UserClothesComposer sends. Unknown ids are skipped, as Arcturus
// does, and so are set ids that are not numbers. False when the reply is not a definition.
inline bool add_clothing(const core::resp::Reply& reply, std::vector<int32_t>& set_ids, std::vector<std::string>& names) {
    if (reply.type != core::resp::Reply::Type::Array || reply.items.size() != 2) return false;
    const auto& name = reply.items[0];
    const auto& sets = reply.items[1];
    if (!name.is_bulk() || !sets.is_bulk()) return false;
    std::string_view rest = sets.str;
    while (!rest.empty()) {
        const size_t comma = rest.find(',');
        const std::string_view part = rest.substr(0, comma);
        int32_t id = 0;
        const auto [end, ec] = std::from_chars(part.data(), part.data() + part.size(), id);
        if (ec == std::errc{} && end == part.data() + part.size()) set_ids.push_back(id);
        rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
    }
    names.push_back(name.str);
    return true;
}

// Sends UserClothesComposer to the user's connection, once Redis has answered. When Redis cannot be reached, or its queue is full,
// the list is sent empty (logged). Nothing is sent when the user has gone offline by then.
void send_user_clothes(Hotel& h, User& user);

}  // namespace hotel
