#include "hotel/persist/persist.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <memory>
#include <ranges>
#include <span>
#include <string_view>
#include <tuple>

#include "cJSON.h"
#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users/user_events.hpp"
#include "platform/platform.hpp"

namespace hotel::persist {

namespace {

const char* TAG = "persist";

using core::redis::Command;
using core::redis::Result;
using core::resp::Reply;

// ---- JSON ----

// Prints o and deletes it.
std::string print(cJSON* o) {
    char* text = cJSON_PrintUnformatted(o);
    std::string s = text ? text : "";
    cJSON_free(text);
    cJSON_Delete(o);
    return s;
}

struct Parsed {
    cJSON* root;
    explicit Parsed(std::string_view json) : root(cJSON_ParseWithLength(json.data(), json.size())) {}
    ~Parsed() { cJSON_Delete(root); }
    Parsed(const Parsed&) = delete;
    Parsed& operator=(const Parsed&) = delete;
    bool object() const { return cJSON_IsObject(root); }
};

const cJSON* item(const cJSON* o, const char* name) { return cJSON_GetObjectItemCaseSensitive(o, name); }

// A number out of range (a hand-edited 1e30, say) is the nearest that fits: casting it would be undefined.
int64_t clamped(double d, int64_t lo, int64_t hi) {
    if (!(d > double(lo))) return lo;  // NaN too
    if (!(d < double(hi))) return hi;  // double(INT64_MAX) is 2^63, itself out of range
    return int64_t(d);
}

int64_t number(const cJSON* o, const char* name, int64_t fallback, int64_t lo = INT64_MIN, int64_t hi = INT64_MAX) {
    const cJSON* v = item(o, name);
    return cJSON_IsNumber(v) ? clamped(v->valuedouble, lo, hi) : fallback;
}

int32_t int32(const cJSON* o, const char* name, int32_t fallback) { return int32_t(number(o, name, fallback, INT32_MIN, INT32_MAX)); }

uint32_t uint32(const cJSON* o, const char* name, uint32_t fallback) { return uint32_t(number(o, name, fallback, 0, UINT32_MAX)); }

std::string string(const cJSON* o, const char* name, std::string_view fallback = "") {
    const cJSON* v = item(o, name);
    return cJSON_IsString(v) ? std::string(v->valuestring) : std::string(fallback);
}

bool boolean(const cJSON* o, const char* name, bool fallback) {
    const cJSON* v = item(o, name);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : fallback;
}

void add(cJSON* o, const char* name, int64_t v) { cJSON_AddNumberToObject(o, name, double(v)); }
void add(cJSON* o, const char* name, const std::string& v) { cJSON_AddStringToObject(o, name, v.c_str()); }
void add_bool(cJSON* o, const char* name, bool v) { cJSON_AddBoolToObject(o, name, v); }

// [[a, b], ...]
cJSON* pairs_array(auto&& range, auto first, auto second) {
    cJSON* a = cJSON_CreateArray();
    for (const auto& x : range) {
        cJSON* p = cJSON_CreateArray();
        cJSON_AddItemToArray(p, cJSON_CreateNumber(double(x.*first)));
        cJSON_AddItemToArray(p, cJSON_CreateNumber(double(x.*second)));
        cJSON_AddItemToArray(a, p);
    }
    return a;
}

template <class Fn>
void each_pair(const cJSON* o, const char* name, Fn fn) {
    const cJSON* a = item(o, name);
    if (!cJSON_IsArray(a)) return;
    const cJSON* p = nullptr;
    cJSON_ArrayForEach(p, a) {
        const cJSON* x = cJSON_GetArrayItem(p, 0);
        const cJSON* y = cJSON_GetArrayItem(p, 1);
        if (cJSON_IsNumber(x) && cJSON_IsNumber(y))
            fn(int32_t(clamped(x->valuedouble, INT32_MIN, INT32_MAX)), int32_t(clamped(y->valuedouble, INT32_MIN, INT32_MAX)));
    }
}

// ---- small parsing ----

std::string hex(std::span<const uint8_t> bytes) {
    static constexpr char DIGITS[] = "0123456789abcdef";
    std::string s;
    for (uint8_t b : bytes) {
        s += DIGITS[b >> 4];
        s += DIGITS[b & 15];
    }
    return s;
}

bool unhex(std::string_view s, std::span<uint8_t> out) {
    if (s.size() != out.size() * 2) return false;
    auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    for (size_t i = 0; i < out.size(); i++) {
        const int hi = digit(s[2 * i]), lo = digit(s[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = uint8_t(hi << 4 | lo);
    }
    return true;
}

template <class T>
bool parse_int(std::string_view s, T& out) {
    const auto [end, err] = std::from_chars(s.data(), s.data() + s.size(), out);
    return err == std::errc() && end == s.data() + s.size();
}

// "x:y" as two integers.
template <class T>
bool parse_pair(std::string_view s, T& x, T& y) {
    const size_t colon = s.find(':');
    return colon != std::string_view::npos && parse_int(s.substr(0, colon), x) && parse_int(s.substr(colon + 1), y);
}

std::string pair_key(int64_t x, int64_t y) { return std::to_string(x) + ":" + std::to_string(y); }

// A flat array of strings, as HGETALL and ZRANGE WITHSCORES reply in RESP2: (field, value) after each other.
bool flat_pairs(const Reply& r) {
    if (r.type != Reply::Type::Array || r.items.size() % 2 != 0) return false;
    for (const Reply& i : r.items)
        if (i.type != Reply::Type::Bulk) return false;
    return true;
}

bool valid_relation(int32_t r) { return r >= int32_t(Relation::None) && r <= int32_t(Relation::Bobba); }

// What EXEC answered: an array of the commands' replies, none an error. Anything else (an error such as EXECABORT, or nil) means
// the transaction did not run, or not all of it.
bool exec_ok(const Result& r) {
    if (!r.ok || r.replies.empty()) return false;
    const Reply& exec = r.replies.back();
    if (exec.type != Reply::Type::Array) return false;
    for (const Reply& i : exec.items)
        if (i.type == Reply::Type::Error) return false;
    return true;
}

// ---- records ----

bool fill_user(const cJSON* o, User& u) {
    u.set_look(string(o, "look", u.look()));
    u.set_motto(string(o, "motto", u.motto()));
    const std::string gender = string(o, "gender", u.gender());
    u.set_gender(gender == "F" ? "F" : "M");
    u.set_home_room(int32(o, "home_room", u.home_room()));
    u.set_credits(int32(o, "credits", u.credits()));
    u.set_pixels(int32(o, "pixels", u.pixels()));
    u.set_points(int32(o, "points", u.points()));
    u.set_respect_points_received(uint32(o, "respect_received", u.respect_points_received()));
    u.set_respect_points_given(uint32(o, "respect_given", u.respect_points_given()));
    u.set_respect_points_to_give(uint32(o, "respect_to_give", u.respect_points_to_give()));
    u.set_pet_respect_points_to_give(uint32(o, "pet_respect_to_give", u.pet_respect_points_to_give()));
    u.set_allow_name_change(boolean(o, "allow_name_change", u.allow_name_change()));
    if (const Rank* rank = find_rank(int32(o, "rank", u.rank().id))) u.set_rank(*rank);
    u.set_achievement_score(int32(o, "achievement_score", u.achievement_score()));
    each_pair(o, "achievements", [&u](int32_t id, int32_t progress) { u.set_achievement_progress(id, progress); });
    each_pair(o, "currencies", [&u](int32_t type, int32_t amount) { u.set_currency(type, amount); });
    if (const cJSON* badges = item(o, "badges"); cJSON_IsArray(badges)) {
        const cJSON* b = nullptr;
        cJSON_ArrayForEach(b, badges) {
            const int32_t id = int32(b, "id", 0);
            const std::string code = string(b, "code");
            // Not the last id there is: a later badge's would be past it.
            if (id > 0 && id < INT32_MAX && !code.empty() && !u.inventory.badges.find(code))
                u.inventory.badges.restore({id, code, int32(b, "slot", 0)});
        }
    }
    if (const cJSON* items = item(o, "items"); cJSON_IsArray(items)) {
        const cJSON* i = nullptr;
        cJSON_ArrayForEach(i, items) {
            inventory::Item it{int32(i, "id", 0), int32(i, "definition", 0), string(i, "extradata"), int32(i, "limited_number", 0),
                               int32(i, "limited_stack", 0)};
            // As badges: not the last id there is. One the inventory has already, or past its limit, is dropped.
            if (it.id > 0 && it.id < INT32_MAX && it.definition_id > 0) u.inventory.items.restore(std::move(it));
        }
    }
    return true;
}

void fill_room(const cJSON* o, Room& r) {
    r.owner_id = int32(o, "owner_id", r.owner_id);
    r.owner_name = string(o, "owner_name", r.owner_name);
    r.name = string(o, "name", r.name);
    r.description = string(o, "description", r.description);
    r.model = string(o, "model", r.model);
    const int32_t state = int32(o, "state", int32_t(r.state));
    if (state >= int32_t(RoomState::Open) && state <= int32_t(RoomState::Invisible)) r.state = RoomState(state);
    r.password = string(o, "password", r.password);
    r.users_max = int32(o, "users_max", r.users_max);
    r.category = int32(o, "category", r.category);
    r.trade_mode = int32(o, "trade_mode", r.trade_mode);
    r.score = int32(o, "score", r.score);
    r.tags.clear();
    if (const cJSON* tags = item(o, "tags"); cJSON_IsArray(tags)) {
        const cJSON* t = nullptr;
        cJSON_ArrayForEach(t, tags) if (cJSON_IsString(t)) r.tags.emplace_back(t->valuestring);
    }
    r.paper_floor = string(o, "paper_floor", r.paper_floor);
    r.paper_wall = string(o, "paper_wall", r.paper_wall);
    r.paper_landscape = string(o, "paper_landscape", r.paper_landscape);
    r.wall_thickness = int32(o, "wall_thickness", r.wall_thickness);
    r.floor_thickness = int32(o, "floor_thickness", r.floor_thickness);
    r.wall_height = int32(o, "wall_height", r.wall_height);
    r.hide_wall = boolean(o, "hide_wall", r.hide_wall);
    r.allow_pets = boolean(o, "allow_pets", r.allow_pets);
    r.mute_option = int32(o, "mute_option", r.mute_option);
    r.kick_option = int32(o, "kick_option", r.kick_option);
    r.ban_option = int32(o, "ban_option", r.ban_option);
    r.chat_mode = int32(o, "chat_mode", r.chat_mode);
    r.chat_weight = int32(o, "chat_weight", r.chat_weight);
    r.chat_speed = int32(o, "chat_speed", r.chat_speed);
    r.chat_distance = int32(o, "chat_distance", r.chat_distance);
    r.chat_protection = int32(o, "chat_protection", r.chat_protection);
}

std::string account_to_json(const core::Account& a) {
    cJSON* o = cJSON_CreateObject();
    add(o, "salt", hex(a.salt));
    add(o, "hash", hex(a.hash));
    add(o, "iterations", int64_t(core::PASSWORD_ITERATIONS));
    return print(o);
}

}  // namespace

std::string user_to_json(const User& u) {
    cJSON* o = cJSON_CreateObject();
    add(o, "username", u.username());
    add(o, "look", u.look());
    add(o, "motto", u.motto());
    add(o, "gender", u.gender());
    add(o, "home_room", u.home_room());
    add(o, "credits", u.credits());
    add(o, "pixels", u.pixels());
    add(o, "points", u.points());
    add(o, "respect_received", u.respect_points_received());
    add(o, "respect_given", u.respect_points_given());
    add(o, "respect_to_give", u.respect_points_to_give());
    add(o, "pet_respect_to_give", u.pet_respect_points_to_give());
    add_bool(o, "allow_name_change", u.allow_name_change());
    add(o, "rank", u.rank().id);
    add(o, "achievement_score", u.achievement_score());
    cJSON_AddItemToObject(o, "achievements",
                          pairs_array(u.achievements(), &User::AchievementProgress::achievement_id, &User::AchievementProgress::progress));
    cJSON_AddItemToObject(o, "currencies", pairs_array(u.currencies(), &Currency::type, &Currency::amount));
    cJSON* badges = cJSON_CreateArray();
    for (const inventory::Badge& b : u.inventory.badges.badges()) {
        cJSON* x = cJSON_CreateObject();
        add(x, "id", b.id);
        add(x, "code", b.code);
        add(x, "slot", b.slot);
        cJSON_AddItemToArray(badges, x);
    }
    cJSON_AddItemToObject(o, "badges", badges);
    cJSON* items = cJSON_CreateArray();
    for (const inventory::Item& i : u.inventory.items.items()) {
        cJSON* x = cJSON_CreateObject();
        add(x, "id", i.id);
        add(x, "definition", i.definition_id);
        add(x, "extradata", i.extradata);
        if (i.limited()) {
            add(x, "limited_number", i.limited_number);
            add(x, "limited_stack", i.limited_stack);
        }
        cJSON_AddItemToArray(items, x);
    }
    cJSON_AddItemToObject(o, "items", items);
    return print(o);
}

bool user_from_json(std::string_view json, User& u) {
    const Parsed p(json);
    return p.object() && fill_user(p.root, u);
}

std::string room_to_json(const Room& r) {
    cJSON* o = cJSON_CreateObject();
    add(o, "owner_id", r.owner_id);
    add(o, "owner_name", r.owner_name);
    add(o, "name", r.name);
    add(o, "description", r.description);
    add(o, "model", r.model);
    add(o, "state", int32_t(r.state));
    add(o, "password", r.password);
    add(o, "users_max", r.users_max);
    add(o, "category", r.category);
    add(o, "trade_mode", r.trade_mode);
    add(o, "score", r.score);
    cJSON* tags = cJSON_CreateArray();
    for (const std::string& t : r.tags) cJSON_AddItemToArray(tags, cJSON_CreateString(t.c_str()));
    cJSON_AddItemToObject(o, "tags", tags);
    add(o, "paper_floor", r.paper_floor);
    add(o, "paper_wall", r.paper_wall);
    add(o, "paper_landscape", r.paper_landscape);
    add(o, "wall_thickness", r.wall_thickness);
    add(o, "floor_thickness", r.floor_thickness);
    add(o, "wall_height", r.wall_height);
    add_bool(o, "hide_wall", r.hide_wall);
    add_bool(o, "allow_pets", r.allow_pets);
    add(o, "mute_option", r.mute_option);
    add(o, "kick_option", r.kick_option);
    add(o, "ban_option", r.ban_option);
    add(o, "chat_mode", r.chat_mode);
    add(o, "chat_weight", r.chat_weight);
    add(o, "chat_speed", r.chat_speed);
    add(o, "chat_distance", r.chat_distance);
    add(o, "chat_protection", r.chat_protection);
    return print(o);
}

bool room_from_json(std::string_view json, Room& r) {
    const Parsed p(json);
    if (!p.object()) return false;
    fill_room(p.root, r);
    return true;
}

// ---- Saver ----

void Saver::Dirty::merge(Dirty&& other) {
    users.merge(other.users);
    rooms.merge(other.rooms);
    pairs.merge(other.pairs);
    accounts.merge(other.accounts);
}

Saver::Saver(Hotel& h, core::AccountStore& accounts, Config config) : h_(h), accounts_(accounts), config_(std::move(config)) {}

void Saver::start(std::function<void(bool)> done) {
    if (loading_ || saving_) return;
    if (h_.users.size() > 0 || !std::ranges::empty(h_.rooms.all())) {
        LOGE(TAG, "the hotel already has users or rooms: not loading over them");
        return done(false);
    }
    loading_ = true;
    std::vector<Command> commands = {
        {"HGETALL", key("accounts")},    {"HGETALL", key("users")},
        {"HGETALL", key("rooms")},       {"HGETALL", key("friendships")},
        {"ZRANGE", key("friend_requests"), "0", "-1", "WITHSCORES"}, {"HGETALL", key("counters")},
    };
    const bool queued = config_.query(std::move(commands), [this, done](Result& r) {
        loading_ = false;
        bool ok = r.ok && r.replies.size() == 6;
        for (size_t i = 0; ok && i < r.replies.size(); i++) ok = flat_pairs(r.replies[i]);
        if (!ok) {
            LOGW(TAG, "could not read the saved hotel%s", r.ok ? ": an unexpected reply" : "");
            return done(false);
        }
        const auto& [accounts, users, rooms, friendships, requests, counters] =
            std::tie(r.replies[0].items, r.replies[1].items, r.replies[2].items, r.replies[3].items, r.replies[4].items,
                     r.replies[5].items);
        size_t skipped = 0;

        size_t n_accounts = 0;
        for (size_t i = 0; i < accounts.size(); i += 2) {
            const Parsed p(accounts[i + 1].str);
            std::array<uint8_t, 16> salt{};
            core::Digest hash{};
            if (!p.object() || number(p.root, "iterations", 0) != core::PASSWORD_ITERATIONS ||
                !unhex(string(p.root, "salt"), salt) || !unhex(string(p.root, "hash"), hash)) {
                LOGE(TAG, "account %s: unreadable, or hashed another way: skipped", accounts[i].str.c_str());
                skipped++;
                continue;
            }
            const auto added = accounts_.restore(accounts[i].str, salt, hash);
            if (added == core::AccountStore::Added::ok) n_accounts++;
            else if (added != core::AccountStore::Added::taken) {  // taken: the configured account's name, set from the configuration
                LOGE(TAG, "account %s: could not be added (the account table is full?)", accounts[i].str.c_str());
                skipped++;
            }
        }

        for (size_t i = 0; i < counters.size(); i += 2) {
            uint32_t next = 0;
            if (!parse_int(counters[i + 1].str, next)) continue;
            if (counters[i].str == "next_user") h_.users.reserve_ids(next);
            if (counters[i].str == "next_room") h_.rooms.reserve_ids(int32_t(next));
        }

        for (size_t i = 0; i < users.size(); i += 2) {
            int32_t id = 0;
            const Parsed p(users[i + 1].str);
            User* u = parse_int(users[i].str, id) && p.object() ? h_.users.restore(id, string(p.root, "username")) : nullptr;
            if (!u) {
                LOGE(TAG, "user %s: unreadable, or its id or name taken: skipped", users[i].str.c_str());
                skipped++;
                continue;
            }
            fill_user(p.root, *u);
            u->take_changes();  // loaded, not changed
        }

        for (size_t i = 0; i < rooms.size(); i += 2) {
            int32_t id = 0;
            const Parsed p(rooms[i + 1].str);
            Room* room = parse_int(rooms[i].str, id) && p.object() ? h_.rooms.restore(id) : nullptr;
            if (!room) {
                LOGE(TAG, "room %s: unreadable, its id taken, or the room table full: skipped", rooms[i].str.c_str());
                skipped++;
                continue;
            }
            fill_room(p.root, *room);
        }

        size_t n_friendships = 0;
        for (size_t i = 0; i < friendships.size(); i += 2) {
            int32_t a = 0, b = 0, ra = 0, rb = 0;
            if (parse_pair(friendships[i].str, a, b) && parse_pair(friendships[i + 1].str, ra, rb) && valid_relation(ra) &&
                valid_relation(rb) && h_.friends.restore_friendship(a, b, Relation(ra), Relation(rb)))
                n_friendships++;
            else
                skipped++;  // one of them may have been removed
        }

        size_t n_requests = 0;
        for (size_t i = 0; i < requests.size(); i += 2) {
            int32_t from = 0, to = 0;
            int64_t order = 0;
            if (parse_pair(requests[i].str, from, to) && parse_int(requests[i + 1].str, order) &&
                h_.friends.restore_request(from, to, order))
                n_requests++;
            else
                skipped++;
        }

        LOGI(TAG, "loaded %u accounts, %u users, %u rooms, %u friendships, %u friend requests%s", unsigned(n_accounts),
             unsigned(h_.users.size()), unsigned(std::ranges::distance(h_.rooms.all())), unsigned(n_friendships),
             unsigned(n_requests), skipped ? " (some skipped: see above)" : "");
        listen();
        saving_ = true;
        done(true);
    });
    if (!queued) {
        loading_ = false;
        LOGW(TAG, "could not read the saved hotel: the Redis queue is full");
        done(false);
    }
}

void Saver::listen() {
    h_.events.listen<UserChanged>([this](Hotel&, const UserChanged& e) {
        if (!(e.what & changed::PERSISTED)) return;
        dirty_.users.insert(e.user.id);
        schedule();
    });
    // The friendships and requests the user had go as FriendsChanged, from the friends listener before this one.
    h_.events.listen<UserRemoving>([this](Hotel&, const UserRemoving& e) {
        dirty_.users.insert(e.user.id);
        schedule();
    });
    h_.events.listen<FriendsChanged>([this](Hotel&, const FriendsChanged& e) {
        dirty_.pairs.insert(std::minmax(e.a, e.b));
        schedule();
    });
    h_.events.listen<RoomChanged>([this](Hotel&, const RoomChanged& e) {
        dirty_.rooms.insert(e.room_id);
        schedule();
    });
    accounts_.on_added([this](const core::Account& a) {
        dirty_.accounts.insert(a.username);
        schedule();
    });
}

// The commit runs once the event is done, after whatever else it posted: it is posted itself.
void Saver::schedule() {
    if (commit_posted_ || in_flight_) return;  // in flight: committed() schedules the next one
    commit_posted_ = platform::post([this] {
        commit_posted_ = false;
        commit();
    });
    // Not posted (the game thread's queue is full): housekeeping commits.
}

void Saver::commit() {
    if (!saving_ || in_flight_) return;
    flush_user_changes(h_);  // the user changes of the events before, which may not have been published yet: into this transaction
    if (dirty_.empty()) return;
    auto written = std::make_shared<Dirty>(std::exchange(dirty_, {}));
    std::vector<Command> commands = transaction(*written);
    in_flight_ = true;
    if (!config_.query(std::move(commands), [this, written](Result& r) { committed(exec_ok(r), std::move(*written)); }))
        committed(false, std::move(*written));
}

void Saver::committed(bool ok, Dirty written) {
    in_flight_ = false;
    if (!ok) {
        // Everything in it is written again with the next one, as it is then: so nothing is saved half.
        if (!failing_) LOGW(TAG, "could not save the hotel: trying again every second");
        failing_ = true;
        failures_++;
        written.merge(std::move(dirty_));
        dirty_ = std::move(written);
        return;
    }
    transactions_++;
    if (failing_) LOGI(TAG, "saving again");
    failing_ = false;
    if (!dirty_.empty()) schedule();
}

void Saver::housekeeping() {
    if (saving_ && !in_flight_ && !dirty_.empty()) commit();
}

std::vector<Command> Saver::transaction(const Dirty& d) const {
    std::vector<Command> c;
    c.push_back({"MULTI"});
    for (int32_t id : d.users) {
        if (const User* u = h_.users.find_by_id(id))
            c.push_back({"HSET", key("users"), std::to_string(id), user_to_json(*u)});
        else
            c.push_back({"HDEL", key("users"), std::to_string(id)});
    }
    for (int32_t id : d.rooms) {
        if (const Room* r = h_.rooms.find(id))
            c.push_back({"HSET", key("rooms"), std::to_string(id), room_to_json(*r)});
        else
            c.push_back({"HDEL", key("rooms"), std::to_string(id)});
    }
    for (const auto& [a, b] : d.pairs) {
        if (h_.friends.are_friends(a, b))
            c.push_back({"HSET", key("friendships"), pair_key(a, b),
                         pair_key(int32_t(h_.friends.relation(a, b)), int32_t(h_.friends.relation(b, a)))});
        else
            c.push_back({"HDEL", key("friendships"), pair_key(a, b)});
        for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, a}}) {
            const int64_t order = h_.friends.request_order(from, to);
            if (order >= 0)
                c.push_back({"ZADD", key("friend_requests"), std::to_string(order), pair_key(from, to)});
            else
                c.push_back({"ZREM", key("friend_requests"), pair_key(from, to)});
        }
    }
    for (const std::string& name : d.accounts)
        if (const core::Account* a = accounts_.find(name); a && a->ready && !a->configured)
            c.push_back({"HSET", key("accounts"), a->username, account_to_json(*a)});
    c.push_back({"HSET", key("counters"), "next_user", std::to_string(h_.users.next_id()), "next_room",
                 std::to_string(h_.rooms.next_id())});
    c.push_back({"EXEC"});
    return c;
}

}  // namespace hotel::persist
