#include "hotel/bots/bot.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "cJSON.h"
#include "core/config.hpp"
#include "hotel/bots/record.hpp"
#include "hotel/hotel.hpp"
#include "hotel/persist/record.hpp"

namespace hotel {

namespace {
constexpr std::array<std::pair<BotType, std::string_view>, 3> TYPE_NAMES{{
    {BotType::Generic, "generic"}, {BotType::Bartender, "bartender"}, {BotType::VisitorLog, "visitor_log"}}};
}  // namespace

std::optional<BotType> bot_type_named(std::string_view name) {
    for (const auto& [t, n] : TYPE_NAMES)
        if (n == name) return t;
    return std::nullopt;
}

std::string_view bot_type_name(BotType t) {
    for (const auto& [x, n] : TYPE_NAMES)
        if (x == t) return n;
    return "generic";
}

std::vector<Bot*> BotStore::inventory_of(int32_t owner_id) {
    std::vector<Bot*> out;
    for (auto& [id, b] : bots_)
        if (b.owner_id == owner_id && b.room_id == 0) out.push_back(&b);
    return out;
}

std::vector<Bot*> BotStore::in_room(int32_t room_id) {
    std::vector<Bot*> out;
    for (auto& [id, b] : bots_)
        if (b.room_id == room_id && room_id != 0) out.push_back(&b);
    return out;
}

size_t BotStore::inventory_size(int32_t owner_id) const {
    return size_t(std::ranges::count_if(bots_, [owner_id](const auto& e) { return e.second.owner_id == owner_id && e.second.room_id == 0; }));
}

Bot* BotStore::restore(int32_t id) {
    if (id <= 0 || bots_.contains(id) || bots_.size() >= core::MAX_BOTS) return nullptr;
    Bot& b = bots_[id];
    b.id = id;
    next_id_ = std::max(next_id_, id + 1);
    return &b;
}

using namespace record;

void bot_to_record(const Bot& b, cJSON* o) {
    add(o, "owner", b.owner_id);
    add(o, "room", b.room_id);
    add(o, "name", b.name);
    add(o, "motto", b.motto);
    add(o, "figure", b.figure);
    add(o, "gender", b.gender);
    add(o, "x", b.x);
    add(o, "y", b.y);
    cJSON_AddNumberToObject(o, "z", b.z);
    add(o, "rotation", b.rotation);
    cJSON* lines = cJSON_CreateArray();
    for (const std::string& l : b.chat_lines) cJSON_AddItemToArray(lines, cJSON_CreateString(l.c_str()));
    cJSON_AddItemToObject(o, "chat_lines", lines);
    add_bool(o, "chat_auto", b.chat_auto);
    add_bool(o, "chat_random", b.chat_random);
    add(o, "chat_delay", b.chat_delay);
    add(o, "dance", b.dance);
    add_bool(o, "walks", b.walks);
    add(o, "type", std::string(bot_type_name(b.type)));
    add(o, "effect", b.effect);
    add(o, "bubble", b.bubble);
}

void bot_from_record(const Hotel& h, const cJSON* o, Bot& b) {
    b.owner_id = int32(o, "owner", 0);
    b.room_id = int32(o, "room", 0);
    if (b.room_id != 0 && !h.rooms.find(b.room_id)) b.room_id = 0;
    b.name = string(o, "name");
    b.motto = string(o, "motto");
    b.figure = string(o, "figure");
    b.gender = string(o, "gender", "M") == "F" ? "F" : "M";
    b.x = int32(o, "x", 0);
    b.y = int32(o, "y", 0);
    b.z = real(o, "z", 0);
    b.rotation = std::clamp<int32_t>(int32(o, "rotation", 0), 0, 7);
    b.chat_lines.clear();
    if (const cJSON* lines = item(o, "chat_lines"); cJSON_IsArray(lines)) {
        const cJSON* l = nullptr;
        cJSON_ArrayForEach(l, lines) if (cJSON_IsString(l)) b.chat_lines.emplace_back(l->valuestring);
    }
    b.chat_auto = boolean(o, "chat_auto", true);
    b.chat_random = boolean(o, "chat_random", true);
    b.chat_delay = std::clamp<int32_t>(int32(o, "chat_delay", 5), 0, BOT_CHAT_DELAY_MAX);
    b.dance = std::clamp<int32_t>(int32(o, "dance", 0), 0, 5);
    b.walks = boolean(o, "walks", false);
    b.type = bot_type_named(string(o, "type", "generic")).value_or(BotType::Generic);
    b.effect = std::max<int32_t>(0, int32(o, "effect", 0));
    b.bubble = int32(o, "bubble", BOT_BUBBLE);
}

}  // namespace hotel
