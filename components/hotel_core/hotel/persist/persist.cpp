#include "hotel/persist/persist.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <ctime>
#include <memory>
#include <ranges>
#include <span>
#include <string_view>
#include <tuple>

#include "cJSON.h"
#include "core/config.hpp"
#include "hotel/events.hpp"
#include "hotel/groups/record.hpp"
#include "hotel/moderation/record.hpp"
#include "hotel/persist/record.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users/user_events.hpp"
#include "platform/platform.hpp"

namespace hotel::persist {

namespace {

using namespace record;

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

std::string account_to_json(const core::Account& a) {
    cJSON* o = cJSON_CreateObject();
    add(o, "salt", hex(a.salt));
    add(o, "hash", hex(a.hash));
    add(o, "iterations", int64_t(core::PASSWORD_ITERATIONS));
    return print(o);
}

}  // namespace

std::string user_to_json(Hotel& h, const User& u) {
    cJSON* o = cJSON_CreateObject();
    add(o, "username", u.username());  // the user's own: UserStore::restore takes it with the id
    h.events.publish(h, UserSaving{u, o});
    return print(o);
}

bool user_from_json(Hotel& h, std::string_view json, User& u) {
    const Parsed p(json);
    if (!p.object()) return false;
    h.events.publish(h, UserLoading{u, p.root});
    return true;
}

std::string group_to_json(const Hotel& h, const Group& g) {
    cJSON* o = cJSON_CreateObject();
    group_to_record(h, g, o);
    return print(o);
}

std::string ticket_to_json(const Ticket& t) {
    cJSON* o = cJSON_CreateObject();
    ticket_to_record(t, o);
    return print(o);
}

std::string room_to_json(Hotel& h, const Room& r) {
    cJSON* o = cJSON_CreateObject();
    h.events.publish(h, RoomSaving{r, o});
    return print(o);
}

bool room_from_json(Hotel& h, std::string_view json, Room& r) {
    const Parsed p(json);
    if (!p.object()) return false;
    h.events.publish(h, RoomLoading{r, p.root});
    return true;
}

// ---- Saver ----

void Saver::Dirty::merge(Dirty&& other) {
    users.merge(other.users);
    rooms.merge(other.rooms);
    groups.merge(other.groups);
    tickets.merge(other.tickets);
    pairs.merge(other.pairs);
    accounts.merge(other.accounts);
}

Saver::Saver(Hotel& h, Config config) : h_(h), accounts_(h.accounts), config_(std::move(config)) {}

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
        {"HGETALL", key("groups")},      {"HGETALL", key("tickets")},
    };
    const bool queued = config_.query(std::move(commands), [this, done](Result& r) {
        loading_ = false;
        bool ok = r.ok && r.replies.size() == 8;
        for (size_t i = 0; ok && i < r.replies.size(); i++) ok = flat_pairs(r.replies[i]);
        if (!ok) {
            LOGW(TAG, "could not read the saved hotel%s", r.ok ? ": an unexpected reply" : "");
            return done(false);
        }
        const auto& [accounts, users, rooms, friendships, requests, counters, groups, tickets] =
            std::tie(r.replies[0].items, r.replies[1].items, r.replies[2].items, r.replies[3].items, r.replies[4].items,
                     r.replies[5].items, r.replies[6].items, r.replies[7].items);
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
            if (counters[i].str == "next_group" && next <= uint32_t(INT32_MAX)) h_.groups.reserve_ids(int32_t(next));
            if (counters[i].str == "next_ticket" && next <= uint32_t(INT32_MAX)) h_.moderation.tickets.reserve_ids(int32_t(next));
            if (counters[i].str == "next_saved_search" && next <= uint32_t(INT32_MAX)) h_.next_saved_search_id = int32_t(next);
            if (counters[i].str == "next_item" && next > 1 && next <= uint32_t(INT32_MAX))
                inventory::ItemsComponent::reserve_id(int32_t(next) - 1);
            if (counters[i].str == "next_badge" && next > 1 && next <= uint32_t(INT32_MAX))
                inventory::BadgesComponent::reserve_id(int32_t(next) - 1);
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
            h_.events.publish(h_, UserLoading{*u, p.root});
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
            h_.events.publish(h_, RoomLoading{*room, p.root});
        }

        // After users and rooms: a group links to its room and members.
        for (size_t i = 0; i < groups.size(); i += 2) {
            int32_t id = 0;
            const Parsed p(groups[i + 1].str);
            const bool readable = parse_int(groups[i].str, id) && p.object();
            // A group whose room or owner is gone (removed while it was not saved) is left out, as one whose id is taken.
            Group* g = readable && h_.rooms.find(int32(p.root, "room", 0)) && h_.users.find_by_id(int32(p.root, "owner", 0))
                           ? h_.groups.restore(id)
                           : nullptr;
            if (!g) {
                LOGE(TAG, "group %s: unreadable, its id taken, or its room or owner gone: skipped", groups[i].str.c_str());
                skipped++;
                continue;
            }
            group_from_record(h_, p.root, *g);
        }

        // After users: a ticket picked by someone no longer a user is open again.
        for (size_t i = 0; i < tickets.size(); i += 2) {
            int32_t id = 0;
            const Parsed p(tickets[i + 1].str);
            Ticket* t = parse_int(tickets[i].str, id) && p.object() ? h_.moderation.tickets.restore(id) : nullptr;
            if (!t) {
                LOGE(TAG, "ticket %s: unreadable, or its id taken: skipped", tickets[i].str.c_str());
                skipped++;
                continue;
            }
            ticket_from_record(h_, p.root, *t);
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

        LOGI(TAG, "loaded %u accounts, %u users, %u rooms, %u groups, %u friendships, %u friend requests%s", unsigned(n_accounts),
             unsigned(h_.users.size()), unsigned(std::ranges::distance(h_.rooms.all())), unsigned(h_.groups.size()),
             unsigned(n_friendships), unsigned(n_requests), skipped ? " (some skipped: see above)" : "");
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
    h_.events.listen<GroupChanged>([this](Hotel&, const GroupChanged& e) {
        dirty_.groups.insert(e.group_id);
        schedule();
    });
    h_.events.listen<TicketChanged>([this](Hotel&, const TicketChanged& e) {
        dirty_.tickets.insert(e.ticket_id);
        schedule();
    });
    // The account moved with the user (login_follows_rename, before this): its record goes from the old name to the new one.
    h_.events.listen<UserRenamed>([this](Hotel&, const UserRenamed& e) {
        dirty_.accounts.insert(e.old_name);
        dirty_.accounts.insert(e.user.username());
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
            c.push_back({"HSET", key("users"), std::to_string(id), user_to_json(h_, *u)});
        else
            c.push_back({"HDEL", key("users"), std::to_string(id)});
    }
    for (int32_t id : d.rooms) {
        if (const Room* r = h_.rooms.find(id))
            c.push_back({"HSET", key("rooms"), std::to_string(id), room_to_json(h_, *r)});
        else
            c.push_back({"HDEL", key("rooms"), std::to_string(id)});
    }
    for (int32_t id : d.groups) {
        if (const Group* g = h_.groups.find(id))
            c.push_back({"HSET", key("groups"), std::to_string(id), group_to_json(h_, *g)});
        else
            c.push_back({"HDEL", key("groups"), std::to_string(id)});
    }
    for (int32_t id : d.tickets) {
        if (Ticket* t = h_.moderation.tickets.find(id))
            c.push_back({"HSET", key("tickets"), std::to_string(id), ticket_to_json(*t)});
        else
            c.push_back({"HDEL", key("tickets"), std::to_string(id)});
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
    // Each by its name exactly as registered: a name no account has so (one renamed away, maybe only in case) is deleted.
    for (const std::string& name : d.accounts) {
        const core::Account* a = accounts_.find(name);
        if (a && a->username == name) {
            if (a->ready && !a->configured) c.push_back({"HSET", key("accounts"), a->username, account_to_json(*a)});
        } else {
            c.push_back({"HDEL", key("accounts"), name});
        }
    }
    c.push_back({"HSET", key("counters"), "next_user", std::to_string(h_.users.next_id()), "next_room",
                 std::to_string(h_.rooms.next_id()), "next_group", std::to_string(h_.groups.next_id()), "next_ticket", std::to_string(h_.moderation.tickets.next_id()), "next_saved_search", std::to_string(h_.next_saved_search_id), "next_item",
                 std::to_string(inventory::ItemsComponent::next_id()), "next_badge",
                 std::to_string(inventory::BadgesComponent::next_id())});
    c.push_back({"EXEC"});
    return c;
}

}  // namespace hotel::persist
