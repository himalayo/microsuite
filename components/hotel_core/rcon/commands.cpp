#include "rcon/commands.hpp"

#include <string>
#include <string_view>

#include "cJSON.h"
#include "hotel/clothing.hpp"
#include "hotel/users.hpp"

namespace rcon {

std::string reply_json(int status, const char* message) {
    cJSON* json = cJSON_CreateObject();
    cJSON_AddNumberToObject(json, "status", status);
    cJSON_AddStringToObject(json, "message", message);
    char* text = cJSON_PrintUnformatted(json);
    std::string out = text ? text : "{\"status\":4,\"message\":\"out of memory\"}";
    cJSON_free(text);
    cJSON_Delete(json);
    return out;
}

namespace {

std::string g_reply;  // the reply to the command being run; game thread only

void reply(int status, const char* message) { g_reply = reply_json(status, message); }

// data.user_id or data.username; nullptr when neither names a user.
hotel::User* find_user(const cJSON* data) {
    const cJSON* id = cJSON_GetObjectItemCaseSensitive(data, "user_id");
    if (cJSON_IsNumber(id)) return id->valueint > 0 ? hotel::g_users.find_by_id(id->valueint) : nullptr;  // free slots have id -1
    const char* name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data, "username"));
    return name ? hotel::g_users.find_by_username(name) : nullptr;
}

// {"user_id" or "username", "effect_id", "duration" (seconds, optional, 0 or less is permanent)}. Like an effect bought in the
// catalogue: one more of it when the user already has it, and an online user's client is told.
void give_effect(const cJSON* data) {
    hotel::User* usr = find_user(data);
    if (!usr) return reply(USER_NOT_FOUND, "user not found");
    const cJSON* effect = cJSON_GetObjectItemCaseSensitive(data, "effect_id");
    if (!cJSON_IsNumber(effect)) return reply(ERROR, "effect_id required");
    const cJSON* duration = cJSON_GetObjectItemCaseSensitive(data, "duration");
    if (duration && !cJSON_IsNumber(duration)) return reply(ERROR, "duration must be a number");
    usr->inventory.effects.create_effect(effect->valueint, duration ? duration->valueint : 86400);
    reply(OK, usr->online ? "" : "user offline; effect stored");
}

// {"user_id" or "username", "clothing_id"}: the catalog_clothing id, as Arcturus's GiveUserClothing. An online user is sent the
// new UserClothes list.
void give_clothing(const cJSON* data) {
    hotel::User* usr = find_user(data);
    if (!usr) return reply(USER_NOT_FOUND, "user not found");
    const cJSON* clothing = cJSON_GetObjectItemCaseSensitive(data, "clothing_id");
    if (!cJSON_IsNumber(clothing)) return reply(ERROR, "clothing_id required");
    if (!usr->inventory.wardrobe.add_clothing(clothing->valueint)) return reply(ERROR, "already owned");
    if (usr->online) hotel::send_user_clothes(*usr);
    reply(OK, usr->online ? "" : "user offline; clothing stored");
}

struct Command {
    const char* key;
    void (*run)(const cJSON* data);
};
constexpr Command COMMANDS[] = {
    {"giveeffect", give_effect},
    {"giveclothing", give_clothing},
};

}  // namespace

std::string run(std::string_view line) {
    g_reply.clear();
    cJSON* json = cJSON_ParseWithLength(line.data(), line.size());
    if (!json) return reply_json(ERROR, "invalid json");
    const char* key = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "key"));
    const cJSON* data = cJSON_GetObjectItemCaseSensitive(json, "data");
    const Command* cmd = nullptr;
    for (const Command& c : COMMANDS)
        if (key && std::string_view(key) == c.key) cmd = &c;
    if (!cmd)
        reply(ERROR, "unknown key");
    else if (!cJSON_IsObject(data))
        reply(ERROR, "data must be an object");
    else
        cmd->run(data);
    cJSON_Delete(json);
    return g_reply.empty() ? reply_json(SYSTEM_ERROR, "no reply") : g_reply;
}

}  // namespace rcon
