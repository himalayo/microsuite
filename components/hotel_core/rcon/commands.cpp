#include "rcon/commands.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "cJSON.h"
#include "core/clock.hpp"
#include "core/redis.hpp"
#include "hotel/users/effects.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users/furniture.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/clothing.hpp"
#include "hotel/users/club.hpp"
#include "hotel/common/text.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/users/appearance.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"
#include "hotel/api/local.hpp"
#include "platform/platform.hpp"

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

// While a command runs (game thread only): its reply, and where to send it. A command that replies later takes done with defer().
std::string g_reply;
Done g_done;

void reply(int status, const char* message) { g_reply = reply_json(status, message); }

// For a command that replies later: the reply callback, which it must call exactly once, with reply_json.
Done defer() {
    Done d = std::move(g_done);
    g_done = nullptr;
    return d;
}

// data.user_id or data.username; nullptr when neither names a user.
hotel::User* find_user(hotel::UserStore& users, const cJSON* data) {
    const cJSON* id = cJSON_GetObjectItemCaseSensitive(data, "user_id");
    if (cJSON_IsNumber(id)) return users.find(hotel::UserRef{id->valueint});
    const char* name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data, "username"));
    return name ? users.find_by_username(name) : nullptr;
}

// {"user_id" or "username", "effect_id", "duration" (seconds, optional, 0 or less is permanent)}. Like an effect bought in the
// catalogue: one more of it when the user already has it, and an online user's client is told.
void give_effect(hotel::Hotel& h, const cJSON* data) {
    hotel::User* usr = find_user(h.users, data);
    if (!usr) return reply(USER_NOT_FOUND, "user not found");
    const cJSON* effect = cJSON_GetObjectItemCaseSensitive(data, "effect_id");
    if (!cJSON_IsNumber(effect)) return reply(ERROR, "effect_id required");
    const cJSON* duration = cJSON_GetObjectItemCaseSensitive(data, "duration");
    if (duration && !cJSON_IsNumber(duration)) return reply(ERROR, "duration must be a number");
    hotel::add_effect(*usr, effect->valueint, duration ? duration->valueint : 86400);
    reply(OK, usr->online() ? "" : "user offline; effect stored");
}

// {"user_id" or "username", "clothing_id"}: the catalog_clothing id, as Arcturus's GiveUserClothing. An online user is sent the
// new UserClothes list.
void give_clothing(hotel::Hotel& h, const cJSON* data) {
    hotel::User* usr = find_user(h.users, data);
    if (!usr) return reply(USER_NOT_FOUND, "user not found");
    const cJSON* clothing = cJSON_GetObjectItemCaseSensitive(data, "clothing_id");
    if (!cJSON_IsNumber(clothing)) return reply(ERROR, "clothing_id required");
    if (!usr->inventory.wardrobe.add_clothing(clothing->valueint)) return reply(ERROR, "already owned");
    if (usr->online()) hotel::send_user_clothes(h, *usr);
    reply(OK, usr->online() ? "" : "user offline; clothing stored");
}

// {"user_id" or "username", "item_id", "extradata" (optional)}: one item of the items_base row item_id in the user's inventory, as
// a purchase would put it there. Not an Arcturus command: its SendGift wraps the item in a gift, and there are no gifts yet. The
// definition is looked up in Redis, so this replies once Redis has answered. An online user's client is told.
void give_item(hotel::Hotel& h, const cJSON* data) {
    hotel::User* usr = find_user(h.users, data);
    if (!usr) return reply(USER_NOT_FOUND, "user not found");
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(data, "item_id");
    if (!cJSON_IsNumber(item)) return reply(ERROR, "item_id required");
    const cJSON* extradata_json = cJSON_GetObjectItemCaseSensitive(data, "extradata");
    if (extradata_json && !cJSON_IsString(extradata_json)) return reply(ERROR, "extradata must be a string");
    if (usr->inventory.items.full()) return reply(ERROR, "inventory full");
    const int32_t item_id = item->valueint;
    std::string extradata = extradata_json ? extradata_json->valuestring : "";
    Done done = defer();
    const bool queued = h.item_definitions.fetch(
        {item_id}, [&h, ref = usr->ref(), extradata = std::move(extradata), done](bool ok, std::vector<hotel::items::Definition>& d) {
            if (!ok) return done(reply_json(SYSTEM_ERROR, "Redis unavailable"));
            if (!d[0]) return done(reply_json(ERROR, "item not found"));
            hotel::User* usr = h.users.find(ref);
            if (!usr) return done(reply_json(USER_NOT_FOUND, "user not found"));
            const hotel::inventory::Item* added = usr->inventory.items.add(d[0]->id(), extradata);
            if (!added) return done(reply_json(ERROR, "inventory full"));
            const int32_t id = added->id;
            hotel::notify_new_items(*usr, {&id, 1});
            done(reply_json(OK, usr->online() ? "" : "user offline; item stored"));
        });
    if (!queued) done(reply_json(SYSTEM_ERROR, "Redis queue full"));
}

// {"user_id" or "username", "type": "HABBO_CLUB", "action": "add"/"+"/"a" or "remove"/"-"/"r", "duration": seconds}, as
// Arcturus's ModifyUserSubscription. Adding extends the current period or starts one; removing takes duration seconds off it, or
// all of it when duration is -1 or left out. An online user's client is told.
void modify_subscription(hotel::Hotel& h, const cJSON* data) {
    hotel::User* usr = find_user(h.users, data);
    if (!usr) return reply(USER_NOT_FOUND, "user not found");
    const char* type = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data, "type"));
    if (!type || std::string_view(type) != "HABBO_CLUB") return reply(ERROR, "type must be HABBO_CLUB");
    const char* action = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data, "action"));
    const std::string_view a = action ? action : "";
    const cJSON* duration_json = cJSON_GetObjectItemCaseSensitive(data, "duration");
    if (duration_json && !cJSON_IsNumber(duration_json)) return reply(ERROR, "duration must be a number");
    const int64_t duration = duration_json ? int64_t(duration_json->valuedouble) : -1;
    const int64_t now_s = core::now_us() / core::US_PER_S;
    if (a == "add" || a == "+" || a == "a") {
        if (duration < 1) return reply(ERROR, "duration must be > 0");
        hotel::add_club(h, *usr, duration, now_s);
    } else if (a == "remove" || a == "-" || a == "r") {
        if (duration != -1 && duration < 1) return reply(ERROR, "duration must be > 0 or -1 to remove all time");
        if (!usr->inventory.club.remove(duration, now_s)) return reply(ERROR, "user has no HABBO_CLUB subscription");
        hotel::club_changed(*usr, now_s);
    } else {
        return reply(ERROR, "action must be add, +, remove or -");
    }
    reply(OK, usr->online() ? "" : "user offline; subscription stored");
}

// {"user_id" or "username", "achievement_id", "progress"}, as Arcturus's ProgressAchievement: adds progress to an online user's
// achievement (see hotel::progress_achievement). The achievement is looked up in Redis, so this replies once Redis has answered.
// Like Arcturus, which only finds online users here, an offline user is "not found".
void progress_achievement(hotel::Hotel& h, const cJSON* data) {
    hotel::User* usr = find_user(h.users, data);
    if (!usr || !usr->online()) return reply(USER_NOT_FOUND, usr ? "user offline" : "user not found");
    const cJSON* id = cJSON_GetObjectItemCaseSensitive(data, "achievement_id");
    const cJSON* amount = cJSON_GetObjectItemCaseSensitive(data, "progress");
    if (!cJSON_IsNumber(id)) return reply(ERROR, "achievement_id required");
    if (!cJSON_IsNumber(amount)) return reply(ERROR, "progress required");
    const int32_t achievement_id = id->valueint;
    const int32_t progress = amount->valueint;
    Done done = defer();
    // Not hotel::query_for, which would skip done for a user removed meanwhile: RCON always replies.
    const bool queued = core::redis::query({{"HGETALL", "achievements"}}, [&h, ref = usr->ref(), achievement_id, progress,
                                                                           done](core::redis::Result& r) {
        if (!r.ok) return done(reply_json(SYSTEM_ERROR, "Redis unavailable"));
        std::vector<hotel::Achievement> all;
        hotel::read_achievements(r.replies[0], all);
        const auto it = std::ranges::find(all, achievement_id, &hotel::Achievement::id);
        if (it == all.end()) return done(reply_json(ERROR, "achievement not found"));
        hotel::User* usr = h.users.find(ref);
        if (!usr) return done(reply_json(USER_NOT_FOUND, "user not found"));
        if (!usr->online()) return done(reply_json(USER_NOT_FOUND, "user offline"));
        switch (hotel::progress_achievement(h, *usr, *it, progress)) {
            case hotel::Progressed::Progress: return done(reply_json(OK, ""));
            case hotel::Progressed::LevelUp: return done(reply_json(OK, "level up"));
            case hotel::Progressed::AlreadyDone: return done(reply_json(OK, "already at the last level"));
        }
    });
    if (!queued) done(reply_json(SYSTEM_ERROR, "Redis queue full"));
}

// {"user_id" or "username", "credits", "motto", "look", "currencies": [[type, amount or null], ...]}, each optional: sets them, as
// an edit of the user's row in Arcturus's database does (a null amount: none of that currency). Arcturus has no such command: its
// tools write the database, which this hotel does not have. An online user's client is told of new credits and points, and their
// room of a new motto or look; the reply's message is "offline" for a user who is not online, as Arcturus's GiveCredits says.
void set_user(hotel::Hotel& h, const cJSON* data) {
    hotel::User* usr = find_user(h.users, data);
    if (!usr) return reply(USER_NOT_FOUND, "user not found");
    const cJSON* credits = cJSON_GetObjectItemCaseSensitive(data, "credits");
    const cJSON* motto = cJSON_GetObjectItemCaseSensitive(data, "motto");
    const cJSON* look = cJSON_GetObjectItemCaseSensitive(data, "look");
    const cJSON* currencies = cJSON_GetObjectItemCaseSensitive(data, "currencies");
    const auto is_int = [](const cJSON* n) { return cJSON_IsNumber(n) && n->valuedouble >= INT32_MIN && n->valuedouble <= INT32_MAX; };
    if ((credits && !is_int(credits)) || (motto && !cJSON_IsString(motto)) || (look && !cJSON_IsString(look)) ||
        (currencies && !cJSON_IsArray(currencies)))
        return reply(ERROR, "credits must be a number, motto and look strings, currencies a list");
    const cJSON* pair = nullptr;
    cJSON_ArrayForEach(pair, currencies) {
        const cJSON* type = cJSON_GetArrayItem(pair, 0);
        const cJSON* amount = cJSON_GetArrayItem(pair, 1);
        if (cJSON_GetArraySize(pair) != 2 || !is_int(type) || !(is_int(amount) || cJSON_IsNull(amount)))
            return reply(ERROR, "each currency must be [type, amount or null]");
    }
    if (motto && hotel::text::chars(motto->valuestring) > hotel::MAX_MOTTO) return reply(ERROR, "motto too long");
    if (credits) {
        usr->set_credits(credits->valueint);
        if (usr->online()) hotel::send_to(*usr, hotel::UserCreditsComposer{*usr});
    }
    cJSON_ArrayForEach(pair, currencies) {
        const int32_t type = cJSON_GetArrayItem(pair, 0)->valueint;
        const cJSON* amount = cJSON_GetArrayItem(pair, 1);
        const int32_t before = usr->currency(type), now = cJSON_IsNull(amount) ? 0 : amount->valueint;
        usr->set_currency(type, now);
        if (usr->online()) hotel::send_to(*usr, hotel::UserPointsComposer{now, int32_t(int64_t(now) - before), type});
    }
    if (motto) usr->set_motto(motto->valuestring);
    if (look) usr->set_look(look->valuestring);
    if ((motto || look) && usr->online())
        if (const hotel::RoomUnit* unit = usr->room ? usr->room->unit_of(*usr) : nullptr) hotel::send_room(*usr->room, hotel::RoomUserDataComposer{unit->id, *usr});
    reply(OK, usr->online() ? "" : "offline");
}

// ---- through the hotel's API, as its client ----

hotel::api::Local* g_api = nullptr;  // RCON's client, while there is one (Client)

using Answer = hotel_api_Answer;

// The reply sent from the game thread (an answer comes on RCON's client thread).
void finish(const Done& done, std::string reply) {
    if (!platform::post([done, reply = std::move(reply)] { done(reply); })) done(reply);  // the queue full: from here, as the hotel does
}

int status_of(const Answer& a) {
    if (a.status == hotel_api_Status_OK) return OK;
    return a.status == hotel_api_Status_NOT_FOUND ? USER_NOT_FOUND : ERROR;
}
const char* message_of(const Answer& a) {
    switch (a.status) {
        case hotel_api_Status_OK: return "";
        case hotel_api_Status_NOT_FOUND: return "user not found";
        case hotel_api_Status_REFUSED: return "refused";
        default: return "bad request";
    }
}

// The request; its answer made into the reply by make (on RCON's client thread), or the reply as its status says.
void ask(const hotel_api_Request& request, std::function<std::string(const Answer&)> make = {}) {
    Done done = defer();
    if (!g_api) return done(reply_json(SYSTEM_ERROR, "no API client"));
    const bool sent = g_api->call(request, [done, make](const Answer& a) {
        finish(done, make ? make(a) : reply_json(status_of(a), message_of(a)));
    });
    if (!sent) done(reply_json(SYSTEM_ERROR, "busy"));
}

template <typename Fill>
hotel_api_Request users_request(pb_size_t which, Fill fill) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = which;
    fill(r.module.users.call);
    return r;
}

int32_t int_of(const cJSON* data, const char* key, int32_t fallback = 0) {
    const cJSON* n = cJSON_GetObjectItemCaseSensitive(data, key);
    return cJSON_IsNumber(n) && n->valuedouble >= INT32_MIN && n->valuedouble <= INT32_MAX ? n->valueint : fallback;
}
std::string str_of(const cJSON* data, const char* key) {
    const char* s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data, key));
    return s ? s : "";
}

// {"user_id", "message"}: Arcturus's alertuser, an alert to one online.
void alert_user(hotel::Hotel&, const cJSON* data) {
    const std::string message = str_of(data, "message");
    ask(users_request(hotel_users_Request_alert_tag, [&](auto& c) {
        c.alert = {.user_id = int_of(data, "user_id"), .text = const_cast<char*>(message.c_str())};
    }));
}

// {"message", "url" (optional)}: Arcturus's hotelalert, to everyone online: a plain alert, or with a url a staff alert linking it.
void hotel_alert(hotel::Hotel&, const cJSON* data) {
    const std::string message = str_of(data, "message"), url = str_of(data, "url");
    ask(users_request(hotel_users_Request_alert_all_tag, [&](auto& c) {
        c.alert_all = {.text = const_cast<char*>(message.c_str()), .link = const_cast<char*>(url.c_str()), .plain = url.empty()};
    }));
}

// {"user_id"} or {"username"}: Arcturus's disconnect, of one online.
void disconnect(hotel::Hotel&, const cJSON* data) {
    const int32_t id = int_of(data, "user_id", -1);
    const std::string name = str_of(data, "username");
    if (id < 0 && name.empty()) return reply(USER_NOT_FOUND, "user not found");
    Done done = defer();
    if (!g_api) return done(reply_json(SYSTEM_ERROR, "no API client"));
    hotel::api::Local* api = g_api;
    const bool sent = api->call(users_request(hotel_users_Request_get_user_tag,
                                              [&](auto& c) {
                                                  c.get_user.online = true;
                                                  if (id >= 0) {
                                                      c.get_user.which_by = hotel_users_GetUser_user_id_tag;
                                                      c.get_user.by.user_id = id;
                                                  } else {
                                                      c.get_user.which_by = hotel_users_GetUser_username_tag;
                                                      c.get_user.by.username = const_cast<char*>(name.c_str());
                                                  }
                                              }),
                                [api, done](const Answer& a) {
                                    if (a.status != hotel_api_Status_OK || a.which_module != hotel_api_Answer_users_tag ||
                                        a.module.users.which_result != hotel_users_Answer_user_tag)
                                        return finish(done, reply_json(ERROR, "user offline"));
                                    const int32_t user_id = a.module.users.result.user.id;
                                    const std::string username = a.module.users.result.user.username ? a.module.users.result.user.username : "";
                                    const bool sent = api->call(
                                        users_request(hotel_users_Request_disconnect_tag, [&](auto& c) { c.disconnect.user_id = user_id; }),
                                        [done, username](const Answer& b) {
                                            finish(done, b.status == hotel_api_Status_OK ? reply_json(OK, (username + " disconnected").c_str())
                                                                                         : reply_json(ERROR, "user offline"));
                                        });
                                    if (!sent) finish(done, reply_json(SYSTEM_ERROR, "busy"));
                                });
    if (!sent) done(reply_json(SYSTEM_ERROR, "busy"));
}

// {"user_id", "duration"}: Arcturus's muteuser: muted for duration seconds, or no longer with 0. Online only (Arcturus also writes an
// offline user's mute to the database, which the hotel does not keep).
void mute_user(hotel::Hotel&, const cJSON* data) {
    const int32_t user_id = int_of(data, "user_id"), duration = int_of(data, "duration");
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_moderation_tag;
    if (duration == 0) {
        r.module.moderation.which_call = hotel_moderation_Request_unmute_tag;
        r.module.moderation.call.unmute.user_id = user_id;
    } else {
        r.module.moderation.which_call = hotel_moderation_Request_mute_tag;
        r.module.moderation.call.mute = {.user_id = user_id, .seconds = duration};
    }
    ask(r);
}

// A currency added, as Arcturus's givecredits, givepixels and givepoints: online or not.
void give_currency(const cJSON* data, std::string currency, const char* amount_key) {
    const int32_t user_id = int_of(data, "user_id"), amount = int_of(data, amount_key);
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_wallet_tag;
    r.module.wallet.which_call = hotel_wallet_Request_credit_tag;
    r.module.wallet.call.credit = {.user_id = user_id, .currency = currency.data(), .amount = amount};
    ask(r);
}
void give_credits(hotel::Hotel&, const cJSON* data) { give_currency(data, "credits", "credits"); }
void give_pixels(hotel::Hotel&, const cJSON* data) { give_currency(data, "0", "pixels"); }
void give_points(hotel::Hotel&, const cJSON* data) { give_currency(data, std::to_string(int_of(data, "type")), "points"); }

// {"user_id", "badge"}: Arcturus's givebadge: each of the badges ("A;B"), online or not, unless they have it; ERROR when one was had.
void give_badge(hotel::Hotel&, const cJSON* data) {
    const int32_t user_id = int_of(data, "user_id", -1);
    const std::string badges = str_of(data, "badge");
    if (user_id == -1) return reply(USER_NOT_FOUND, "user not found");
    if (badges.empty()) return reply(SYSTEM_ERROR, "no badge");
    std::vector<std::string> codes;
    for (size_t start = 0; start <= badges.size();) {
        const size_t end = std::min(badges.find(';', start), badges.size());
        codes.push_back(badges.substr(start, end - start));
        start = end + 1;
    }
    Done done = defer();
    if (!g_api) return done(reply_json(SYSTEM_ERROR, "no API client"));
    struct Giving {
        hotel::api::Local* api;
        Done done;
        int32_t user_id;
        std::vector<std::string> codes;
        size_t next = 0;
        std::string had;  // the codes they had
        bool not_found = false;
    };
    auto giving = std::make_shared<Giving>(
        Giving{.api = g_api, .done = done, .user_id = user_id, .codes = std::move(codes), .next = 0, .had = {}, .not_found = false});
    // Each in turn, on RCON's client thread once the first is sent. step holds itself (through its captures) until the last answer:
    // what it uses after letting go of itself is copied out first, as letting go destroys its captures.
    auto step = std::make_shared<std::function<void()>>();
    *step = [giving, step] {
        const std::shared_ptr<Giving> g = giving;
        const std::shared_ptr<std::function<void()>> self = step;
        if (g->not_found || g->next == g->codes.size()) {
            *self = nullptr;  // the cycle through the closure broken: giving and step above are gone from here on
            if (g->not_found) return finish(g->done, reply_json(USER_NOT_FOUND, "user not found"));
            return finish(g->done, g->had.empty() ? reply_json(OK, "") : reply_json(ERROR, ("already owned: " + g->had).c_str()));
        }
        const std::string code = g->codes[g->next++];
        hotel_api_Request r = hotel_api_Request_init_zero;
        r.which_module = hotel_api_Request_inventory_tag;
        r.module.inventory.which_call = hotel_inventory_Request_give_badge_tag;
        r.module.inventory.call.give_badge = {.user_id = g->user_id, .code = const_cast<char*>(code.c_str())};
        const bool sent = g->api->call(r, [g, self, code](const Answer& a) {
            if (a.status == hotel_api_Status_NOT_FOUND) g->not_found = true;
            else if (a.status != hotel_api_Status_OK || !a.module.inventory.result.given.given)
                g->had += (g->had.empty() ? "" : ";") + code;
            (*self)();
        });
        if (!sent) {
            *self = nullptr;
            finish(g->done, reply_json(SYSTEM_ERROR, "busy"));
        }
    };
    (*step)();
}

struct Command {
    const char* key;
    void (*run)(hotel::Hotel& h, const cJSON* data);
};
constexpr Command COMMANDS[] = {
    {"giveeffect", give_effect},
    {"giveclothing", give_clothing},
    {"giveitem", give_item},
    {"modifysubscription", modify_subscription},
    {"progressachievement", progress_achievement},
    {"setuser", set_user},
    // Through the hotel's API (Client):
    {"alertuser", alert_user},
    {"disconnect", disconnect},
    {"hotelalert", hotel_alert},
    {"muteuser", mute_user},
    {"givebadge", give_badge},
    {"givecredits", give_credits},
    {"givepixels", give_pixels},
    {"givepoints", give_points},
};

}  // namespace

void run(hotel::Hotel& h, std::string_view line, Done done) {
    g_reply.clear();
    cJSON* json = cJSON_ParseWithLength(line.data(), line.size());
    if (!json) return done(reply_json(ERROR, "invalid json"));
    g_done = std::move(done);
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
        cmd->run(h, data);
    cJSON_Delete(json);
    Done d = defer();
    if (d) d(g_reply.empty() ? reply_json(SYSTEM_ERROR, "no reply") : g_reply);  // empty when the command took it to reply later
}

hotel::api::Grants grants() {
    hotel::api::Grants g;
    g.calls(hotel_api_Request_users_tag, {hotel_users_Request_get_user_tag, hotel_users_Request_alert_tag, hotel_users_Request_alert_all_tag,
                                          hotel_users_Request_disconnect_tag});
    g.calls(hotel_api_Request_moderation_tag, {hotel_moderation_Request_mute_tag, hotel_moderation_Request_unmute_tag});
    g.calls(hotel_api_Request_inventory_tag, {hotel_inventory_Request_give_badge_tag});
    g.calls(hotel_api_Request_wallet_tag, {hotel_wallet_Request_credit_tag});
    return g;
}

Client::Client(hotel::api::Api& api)
    : local_(std::make_unique<hotel::api::Local>(
          api, hotel::api::Local::Options{.runs = hotel::api::Local::Runs::OwnThread, .name = "rcon", .stack_bytes = 8 * 1024,
                                          .grants = grants()})) {
    g_api = local_.get();
}

Client::~Client() { g_api = nullptr; }

}  // namespace rcon
