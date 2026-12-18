#include "hotel/persist/persist.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <ctime>
#include <memory>
#include <ranges>
#include <set>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "cJSON.h"
#include "core/config.hpp"
#include "hotel/events.hpp"
#include "hotel/bots/record.hpp"
#include "hotel/forums/record.hpp"
#include "hotel/groups/record.hpp"
#include "hotel/moderation/record.hpp"
#include "hotel/pets/record.hpp"
#include "hotel/common/record.hpp"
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

// A value longer than a reply may hold, which the reader gave as an error in its place (core::resp::TOO_LONG).
bool too_long(const Reply& r) { return r.type == Reply::Type::Error && r.str == core::resp::TOO_LONG; }

// A flat array of strings, as HGETALL and ZRANGE WITHSCORES reply in RESP2: (field, value) after each other. A value may be too long
// to have been read (too_long): each_pair skips it.
bool flat_pairs(const Reply& r) {
    if (r.type != Reply::Type::Array || r.items.size() % 2 != 0) return false;
    for (size_t i = 0; i < r.items.size(); i++)
        if (r.items[i].type != Reply::Type::Bulk && !(i % 2 == 1 && too_long(r.items[i]))) return false;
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

bool user_from_json(Hotel& h, std::string_view json, User& u) {
    const Parsed p(json);
    if (!p.object()) return false;
    h.events.publish(h, UserLoading{u, p.root});
    return true;
}

bool room_from_json(Hotel& h, std::string_view json, Room& r) {
    const Parsed p(json);
    if (!p.object()) return false;
    h.rooms.events.publish(h, RoomLoading{r, p.root});
    return true;
}

namespace {

// ---- what is kept by id ----

// A kind of record the hotel keeps by id, each in a hash of its own (KEY: id -> the record as JSON), as Saved<T> describes it:
//   find(h, id)              the record to write, or nullptr when it is gone (its field is deleted then)
//   write(h, x, o)           its fields into the object o
//   restore(h, id, o)        a saved one made again in its store, from its record o, to fill in; nullptr to skip it (SKIPPED says why)
//   read(h, o, x)            fills in one just restored
//   listen(h, mark)          mark(id) whenever one changes, is made or is removed
//   loaded(h)                (when it has one) once every kind is loaded
// The Saver does the same with each (load, note what changed, write it), so a new kind is a Saved<T> and an entry in Kept.
template <class T>
struct Saved;

template <>
struct Saved<User> {
    static constexpr const char* KEY = "users";
    static constexpr const char* SKIPPED = "unreadable, or its id or name taken";
    static User* find(Hotel& h, int32_t id) { return h.users.find_by_id(id); }
    static void write(Hotel& h, const User& u, cJSON* o) {
        add(o, "username", u.username());  // the user's own: UserStore::restore takes it with the id
        h.events.publish(h, UserSaving{u, o});
    }
    static User* restore(Hotel& h, int32_t id, const cJSON* o) { return h.users.restore(id, string(o, "username")); }
    static void read(Hotel& h, const cJSON* o, User& u) {
        h.events.publish(h, UserLoading{u, o});
        u.take_changes();  // loaded, not changed
    }
    static void listen(Hotel& h, auto mark) {
        h.events.listen<UserChanged>([mark](Hotel&, const UserChanged& e) {
            if (e.what & changed::PERSISTED) mark(e.user.id);
        });
        // The friendships and requests the user had go as FriendsChanged, from the friends listener before this one.
        h.events.listen<UserRemoving>([mark](Hotel&, const UserRemoving& e) { mark(e.user.id); });
    }
};

template <>
struct Saved<Room> {
    static constexpr const char* KEY = "rooms";
    static constexpr const char* SKIPPED = "unreadable, its id taken, or the room table full";
    static Room* find(Hotel& h, int32_t id) { return h.rooms.find(id); }
    static void write(Hotel& h, const Room& r, cJSON* o) { h.rooms.events.publish(h, RoomSaving{r, o}); }
    static Room* restore(Hotel& h, int32_t id, const cJSON*) { return h.rooms.restore(id); }
    static void read(Hotel& h, const cJSON* o, Room& r) { h.rooms.events.publish(h, RoomLoading{r, o}); }
    static void listen(Hotel& h, auto mark) {
        h.events.listen<RoomChanged>([mark](Hotel&, const RoomChanged& e) { mark(e.room_id); });
    }
};

template <>
struct Saved<Group> {
    static constexpr const char* KEY = "groups";
    static constexpr const char* SKIPPED = "unreadable, its id taken, or its room or owner gone";
    static Group* find(Hotel& h, int32_t id) { return h.groups.find(id); }
    static void write(Hotel& h, const Group& g, cJSON* o) { group_to_record(h, g, o); }
    // A group whose room or owner is gone (removed while it was not saved) is left out, as one whose id is taken.
    static Group* restore(Hotel& h, int32_t id, const cJSON* o) {
        return h.rooms.find(int32(o, "room", 0)) && h.users.find_by_id(int32(o, "owner", 0)) ? h.groups.restore(id) : nullptr;
    }
    static void read(Hotel& h, const cJSON* o, Group& g) { group_from_record(h, o, g); }
    static void listen(Hotel& h, auto mark) {
        h.events.listen<GroupChanged>([mark](Hotel&, const GroupChanged& e) { mark(e.group_id); });
    }
};

template <>
struct Saved<Ticket> {
    static constexpr const char* KEY = "tickets";
    static constexpr const char* SKIPPED = "unreadable, or its id taken";
    static Ticket* find(Hotel& h, int32_t id) { return h.moderation.tickets.find(id); }
    static void write(Hotel&, const Ticket& t, cJSON* o) { ticket_to_record(t, o); }
    static Ticket* restore(Hotel& h, int32_t id, const cJSON*) { return h.moderation.tickets.restore(id); }
    static void read(Hotel& h, const cJSON* o, Ticket& t) { ticket_from_record(h, o, t); }
    static void listen(Hotel& h, auto mark) {
        h.events.listen<TicketChanged>([mark](Hotel&, const TicketChanged& e) { mark(e.ticket_id); });
    }
};

template <>
struct Saved<ForumThread> {
    static constexpr const char* KEY = "forum_threads";
    static constexpr const char* SKIPPED = "unreadable, its id taken, or its group gone";
    static ForumThread* find(Hotel& h, int32_t id) { return h.forums.find(id); }
    static void write(Hotel&, const ForumThread& t, cJSON* o) { thread_to_record(t, o); }
    static ForumThread* restore(Hotel& h, int32_t id, const cJSON* o) {
        return h.groups.find(int32(o, "group", 0)) ? h.forums.restore_thread(id) : nullptr;
    }
    static void read(Hotel&, const cJSON* o, ForumThread& t) { thread_from_record(o, t); }
    static void listen(Hotel& h, auto mark) {
        h.events.listen<ForumThreadChanged>([mark](Hotel&, const ForumThreadChanged& e) { mark(e.thread_id); });
    }
};

template <>
struct Saved<ForumPost> {
    static constexpr const char* KEY = "forum_posts";
    static constexpr const char* SKIPPED = "unreadable, its id taken, or its thread gone";
    static const ForumPost* find(Hotel& h, int32_t id) { return h.forums.find_post(id); }
    static void write(Hotel&, const ForumPost& p, cJSON* o) { post_to_record(p, o); }
    static ForumPost* restore(Hotel& h, int32_t id, const cJSON* o) { return h.forums.restore_post(id, int32(o, "thread", 0)); }
    static void read(Hotel&, const cJSON* o, ForumPost& p) { post_from_record(o, p); }
    static void listen(Hotel& h, auto mark) {
        h.events.listen<ForumPostChanged>([mark](Hotel&, const ForumPostChanged& e) { mark(e.post_id); });
    }
    static void loaded(Hotel& h) { h.forums.loaded(); }  // posts in order, and counted toward the limits
};

template <>
struct Saved<ForumViews> {
    static constexpr const char* KEY = "forum_views";
    static constexpr const char* SKIPPED = "unreadable, or its group gone";
    static const ForumViews* find(Hotel& h, int32_t group_id) { return h.forums.views_of(group_id); }
    static void write(Hotel&, const ForumViews& v, cJSON* o) { views_to_record(v, o); }
    static ForumViews* restore(Hotel& h, int32_t group_id, const cJSON*) {
        return h.groups.find(group_id) ? h.forums.restore_views(group_id) : nullptr;
    }
    static void read(Hotel&, const cJSON* o, ForumViews& v) { views_from_record(o, v); }
    static void listen(Hotel& h, auto mark) {
        h.events.listen<ForumViewsChanged>([mark](Hotel&, const ForumViewsChanged& e) { mark(e.group_id); });
    }
};

template <>
struct Saved<Pet> {
    static constexpr const char* KEY = "pets";
    static constexpr const char* SKIPPED = "unreadable, its id taken, or its owner gone";
    static const Pet* find(Hotel& h, int32_t id) { return h.pets.store.find(id); }
    static void write(Hotel&, const Pet& p, cJSON* o) { pet_to_record(p, o); }
    static Pet* restore(Hotel& h, int32_t id, const cJSON* o) {
        return h.users.find_by_id(int32(o, "owner", 0)) ? h.pets.store.restore(id) : nullptr;
    }
    static void read(Hotel& h, const cJSON* o, Pet& p) { pet_from_record(h, o, p); }
    static void listen(Hotel& h, auto mark) {
        h.events.listen<PetChanged>([mark](Hotel&, const PetChanged& e) { mark(e.pet_id); });
    }
};

template <>
struct Saved<Bot> {
    static constexpr const char* KEY = "bots";
    static constexpr const char* SKIPPED = "unreadable, its id taken, or its owner gone";
    static const Bot* find(Hotel& h, int32_t id) { return h.bots.find(id); }
    static void write(Hotel&, const Bot& b, cJSON* o) { bot_to_record(b, o); }
    static Bot* restore(Hotel& h, int32_t id, const cJSON* o) {
        return h.users.find_by_id(int32(o, "owner", 0)) ? h.bots.restore(id) : nullptr;
    }
    static void read(Hotel& h, const cJSON* o, Bot& b) { bot_from_record(h, o, b); }
    static void listen(Hotel& h, auto mark) {
        h.events.listen<BotChanged>([mark](Hotel&, const BotChanged& e) { mark(e.bot_id); });
    }
};

template <>
struct Saved<MarketOffer> {
    static constexpr const char* KEY = "marketplace";
    static constexpr const char* SKIPPED = "unreadable, its id taken, or its seller gone";
    static const MarketOffer* find(Hotel& h, int32_t id) { return h.marketplace.find(id); }
    static void write(Hotel&, const MarketOffer& o, cJSON* rec) { market_offer_to_record(o, rec); }
    static MarketOffer* restore(Hotel& h, int32_t id, const cJSON* rec) {
        const int32_t seller = int32(rec, "seller", NO_SELLER);
        return seller == NO_SELLER || h.users.find_by_id(seller) ? h.marketplace.restore(id) : nullptr;
    }
    static void read(Hotel&, const cJSON* rec, MarketOffer& o) { market_offer_from_record(rec, o); }
    static void listen(Hotel& h, auto mark) {
        h.events.listen<MarketOfferChanged>([mark](Hotel&, const MarketOfferChanged& e) { mark(e.offer_id); });
    }
};

// Every kind kept by id, in the order they are loaded: what a record links to is loaded before it (a group's room and members, a
// ticket's moderator, a forum's group, a post's thread).
using Kept = std::tuple<User, Room, Group, Ticket, ForumThread, ForumPost, ForumViews, Pet, Bot, MarketOffer>;
constexpr size_t KEPT = std::tuple_size_v<Kept>;

// T's place in Kept.
template <class T, size_t I = 0>
constexpr size_t kept_index() {
    static_assert(I < KEPT, "not a kind kept by id: add it to Kept");
    if constexpr (std::is_same_v<std::tuple_element_t<I, Kept>, T>) return I;
    else return kept_index<T, I + 1>();
}

// fn.template operator()<T, I>() for each kind T of Kept, I its place, in order.
template <class Fn>
void each_kept(Fn&& fn) {
    [&]<size_t... I>(std::index_sequence<I...>) { (fn.template operator()<std::tuple_element_t<I, Kept>, I>(), ...); }(
        std::make_index_sequence<KEPT>{});
}

template <class T>
std::string to_json(Hotel& h, const T& x) {
    cJSON* o = cJSON_CreateObject();
    Saved<T>::write(h, x, o);
    return print(o);
}

// ---- counters ----

// The id each sequence gives next, kept so an id is never given twice (a removed user's, room's, ... included). A saved value out of
// 1..INT32_MAX is ignored.
struct Counter {
    const char* name;
    int64_t (*next)(const Hotel&);
    void (*reserve)(Hotel&, int32_t next);  // the store gives next or later from now on
};

constexpr Counter COUNTERS[] = {
    {"next_user", [](const Hotel& h) { return int64_t(h.users.next_id()); }, [](Hotel& h, int32_t n) { h.users.reserve_ids(uint32_t(n)); }},
    {"next_room", [](const Hotel& h) { return int64_t(h.rooms.next_id()); }, [](Hotel& h, int32_t n) { h.rooms.reserve_ids(n); }},
    {"next_group", [](const Hotel& h) { return int64_t(h.groups.next_id()); }, [](Hotel& h, int32_t n) { h.groups.reserve_ids(n); }},
    {"next_ticket", [](const Hotel& h) { return int64_t(h.moderation.tickets.next_id()); },
     [](Hotel& h, int32_t n) { h.moderation.tickets.reserve_ids(n); }},
    {"next_forum_thread", [](const Hotel& h) { return int64_t(h.forums.next_thread_id()); },
     [](Hotel& h, int32_t n) { h.forums.reserve_thread_ids(n); }},
    {"next_forum_post", [](const Hotel& h) { return int64_t(h.forums.next_post_id()); },
     [](Hotel& h, int32_t n) { h.forums.reserve_post_ids(n); }},
    {"next_pet", [](const Hotel& h) { return int64_t(h.pets.store.next_id()); }, [](Hotel& h, int32_t n) { h.pets.store.reserve_ids(n); }},
    {"next_bot", [](const Hotel& h) { return int64_t(h.bots.next_id()); }, [](Hotel& h, int32_t n) { h.bots.reserve_ids(n); }},
    {"next_market_offer", [](const Hotel& h) { return int64_t(h.marketplace.next_id()); },
     [](Hotel& h, int32_t n) { h.marketplace.reserve_ids(n); }},
    {"next_saved_search", [](const Hotel& h) { return int64_t(h.next_saved_search_id); },
     [](Hotel& h, int32_t n) { h.next_saved_search_id = std::max(h.next_saved_search_id, n); }},
    // Items and badges number themselves from the last id given.
    {"next_item", [](const Hotel&) { return int64_t(inventory::ItemsComponent::next_id()); },
     [](Hotel&, int32_t n) { inventory::ItemsComponent::reserve_id(n - 1); }},
    {"next_badge", [](const Hotel&) { return int64_t(inventory::BadgesComponent::next_id()); },
     [](Hotel&, int32_t n) { inventory::BadgesComponent::reserve_id(n - 1); }},
};

// fn(field, value) for each pair of a flat reply (flat_pairs). One whose value was too long to read is logged and skipped (counted
// in skipped), and stays as it is in Redis: one record grown too long costs only itself, and the hotel still starts.
template <class Fn>
void each_pair(const char* what, const std::vector<Reply>& items, size_t& skipped, Fn fn) {
    for (size_t i = 0; i + 1 < items.size(); i += 2) {
        if (items[i + 1].type != Reply::Type::Bulk) {
            LOGE(TAG, "%s %s: longer than the %u bytes a load reads: skipped", what, items[i].str.c_str(), unsigned(core::RESP_MAX_BULK));
            skipped++;
            continue;
        }
        fn(std::string_view{items[i].str}, std::string_view{items[i + 1].str});
    }
}

// The kind's saved records loaded into the hotel; how many.
template <class T>
size_t load_kept(Hotel& h, const std::vector<Reply>& items, size_t& skipped) {
    size_t loaded = 0;
    each_pair(Saved<T>::KEY, items, skipped, [&](std::string_view field, std::string_view json) {
        int32_t id = 0;
        const Parsed p(json);
        T* x = parse_int(field, id) && p.object() ? Saved<T>::restore(h, id, p.root) : nullptr;
        if (!x) {
            LOGE(TAG, "%s %.*s: %s: skipped", Saved<T>::KEY, int(field.size()), field.data(), Saved<T>::SKIPPED);
            skipped++;
            return;
        }
        Saved<T>::read(h, p.root, *x);
        loaded++;
    });
    return loaded;
}

}  // namespace

std::string user_to_json(Hotel& h, const User& u) { return to_json(h, u); }
std::string room_to_json(Hotel& h, const Room& r) { return to_json(h, r); }

namespace {

// The replies start with these, then one HGETALL per kind of Kept.
enum : size_t { ACCOUNTS_REPLY, COUNTERS_REPLY, FRIENDSHIPS_REPLY, REQUESTS_REPLY, FIXED_REPLIES };

}  // namespace

// ---- Saver ----

struct Saver::Dirty {
    std::array<std::set<int32_t>, KEPT> kept;     // by Kept's order: the ids to write
    std::set<std::pair<int32_t, int32_t>> pairs;  // (a, b), a < b: their friendship and requests
    std::set<std::string> accounts;               // usernames

    bool empty() const {
        return pairs.empty() && accounts.empty() && std::ranges::all_of(kept, [](const auto& ids) { return ids.empty(); });
    }
    void merge(Dirty&& other) {
        for (size_t i = 0; i < KEPT; i++) kept[i].merge(other.kept[i]);
        pairs.merge(other.pairs);
        accounts.merge(other.accounts);
    }
};

Saver::Saver(Hotel& h, Config config)
    : h_(h), accounts_(h.accounts), config_(std::move(config)), dirty_(std::make_unique<Dirty>()) {}

Saver::~Saver() = default;

bool Saver::idle() const { return !in_flight_ && dirty_->empty(); }

void Saver::start(std::function<void(bool)> done) {
    if (loading_ || saving_) return;
    if (h_.users.size() > 0 || !std::ranges::empty(h_.rooms.all())) {
        LOGE(TAG, "the hotel already has users or rooms: not loading over them");
        return done(false);
    }
    loading_ = true;
    std::vector<Command> commands = {
        {"HGETALL", key("accounts")},
        {"HGETALL", key("counters")},
        {"HGETALL", key("friendships")},
        {"ZRANGE", key("friend_requests"), "0", "-1", "WITHSCORES"},
    };
    each_kept([&]<class T, size_t>() { commands.push_back({"HGETALL", key(Saved<T>::KEY)}); });
    const bool queued = config_.query(std::move(commands), [this, done](Result& r) {
        loading_ = false;
        bool ok = r.ok && r.replies.size() == FIXED_REPLIES + KEPT;
        for (size_t i = 0; ok && i < r.replies.size(); i++) ok = flat_pairs(r.replies[i]);
        if (!ok) {
            LOGW(TAG, "could not read the saved hotel%s", r.ok ? ": an unexpected reply" : "");
            return done(false);
        }
        size_t skipped = 0;

        size_t n_accounts = 0;
        each_pair("account", r.replies[ACCOUNTS_REPLY].items, skipped, [&](std::string_view name, std::string_view json) {
            const Parsed p(json);
            std::array<uint8_t, 16> salt{};
            core::Digest hash{};
            if (!p.object() || number(p.root, "iterations", 0) != core::PASSWORD_ITERATIONS ||
                !unhex(string(p.root, "salt"), salt) || !unhex(string(p.root, "hash"), hash)) {
                LOGE(TAG, "account %.*s: unreadable, or hashed another way: skipped", int(name.size()), name.data());
                skipped++;
                return;
            }
            const auto added = accounts_.restore(std::string(name), salt, hash);
            if (added == core::AccountStore::Added::ok) n_accounts++;
            else if (added != core::AccountStore::Added::taken) {  // taken: the configured account's name, set from the configuration
                LOGE(TAG, "account %.*s: could not be added (the account table is full?)", int(name.size()), name.data());
                skipped++;
            }
        });

        each_pair("counter", r.replies[COUNTERS_REPLY].items, skipped, [&](std::string_view name, std::string_view value) {
            int32_t next = 0;
            if (!parse_int(value, next) || next < 1) return;
            for (const Counter& c : COUNTERS)
                if (name == c.name) c.reserve(h_, next);
        });

        std::string loaded;
        each_kept([&]<class T, size_t I>() {
            const size_t n = load_kept<T>(h_, r.replies[FIXED_REPLIES + I].items, skipped);
            loaded += ", " + std::to_string(n) + " " + Saved<T>::KEY;
        });
        each_kept([&]<class T, size_t>() {
            if constexpr (requires { Saved<T>::loaded(h_); }) Saved<T>::loaded(h_);
        });

        size_t n_friendships = 0;
        each_pair("friendship", r.replies[FRIENDSHIPS_REPLY].items, skipped, [&](std::string_view pair, std::string_view relations) {
            int32_t a = 0, b = 0, ra = 0, rb = 0;
            if (parse_pair(pair, a, b) && parse_pair(relations, ra, rb) && valid_relation(ra) && valid_relation(rb) &&
                h_.friends.restore_friendship(a, b, Relation(ra), Relation(rb)))
                n_friendships++;
            else
                skipped++;  // one of them may have been removed
        });

        size_t n_requests = 0;
        each_pair("friend request", r.replies[REQUESTS_REPLY].items, skipped, [&](std::string_view pair, std::string_view score) {
            int32_t from = 0, to = 0;
            int64_t order = 0;
            if (parse_pair(pair, from, to) && parse_int(score, order) && h_.friends.restore_request(from, to, order)) n_requests++;
            else skipped++;
        });

        LOGI(TAG, "loaded %u accounts%s, %u friendships, %u friend requests%s", unsigned(n_accounts), loaded.c_str(),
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
    each_kept([this]<class T, size_t I>() {
        Saved<T>::listen(h_, [this](int32_t id) {
            dirty_->kept[I].insert(id);
            schedule();
        });
    });
    h_.events.listen<FriendsChanged>([this](Hotel&, const FriendsChanged& e) {
        dirty_->pairs.insert(std::minmax(e.a, e.b));
        schedule();
    });
    // The account moved with the user (login_follows_rename, before this): its record goes from the old name to the new one.
    h_.events.listen<UserRenamed>([this](Hotel&, const UserRenamed& e) {
        dirty_->accounts.insert(e.old_name);
        dirty_->accounts.insert(e.user.username());
        schedule();
    });
    accounts_.on_added([this](const core::Account& a) {
        dirty_->accounts.insert(a.username);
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
    if (dirty_->empty()) return;
    auto written = std::exchange(dirty_, std::make_unique<Dirty>());
    std::vector<Command> commands = transaction(*written);
    in_flight_ = true;
    auto shared = std::make_shared<std::unique_ptr<Dirty>>(std::move(written));
    if (!config_.query(std::move(commands), [this, shared](Result& r) { committed(exec_ok(r), std::move(*shared)); }))
        committed(false, std::move(*shared));
}

void Saver::committed(bool ok, std::unique_ptr<Dirty> written) {
    in_flight_ = false;
    if (!ok) {
        // Everything in it is written again with the next one, as it is then: so nothing is saved half.
        if (!failing_) LOGW(TAG, "could not save the hotel: trying again every second");
        failing_ = true;
        failures_++;
        written->merge(std::move(*dirty_));
        dirty_ = std::move(written);
        return;
    }
    transactions_++;
    if (failing_) LOGI(TAG, "saving again");
    failing_ = false;
    if (!dirty_->empty()) schedule();
}

void Saver::housekeeping() {
    if (saving_ && !in_flight_ && !dirty_->empty()) commit();
}

std::vector<Command> Saver::transaction(const Dirty& d) const {
    std::vector<Command> c;
    c.push_back({"MULTI"});
    each_kept([&]<class T, size_t I>() {
        for (const int32_t id : d.kept[I]) {
            const T* x = Saved<T>::find(h_, id);
            if (!x) {
                c.push_back({"HDEL", key(Saved<T>::KEY), std::to_string(id)});
                continue;
            }
            std::string json = to_json(h_, *x);
            // Longer than a load reads (core::RESP_MAX_BULK): written, it would fail every load after, and the hotel would not
            // start again. The record saved before stays instead, and only this one's changes are lost.
            if (json.size() > core::RESP_MAX_BULK) {
                LOGE(TAG, "%s %ld: its record is %u bytes, past the %u a load reads: not saved", Saved<T>::KEY, long(id),
                     unsigned(json.size()), unsigned(core::RESP_MAX_BULK));
                continue;
            }
            c.push_back({"HSET", key(Saved<T>::KEY), std::to_string(id), std::move(json)});
        }
    });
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
    Command counters{"HSET", key("counters")};
    for (const Counter& k : COUNTERS) {
        counters.push_back(k.name);
        counters.push_back(std::to_string(k.next(h_)));
    }
    c.push_back(std::move(counters));
    c.push_back({"EXEC"});
    return c;
}

}  // namespace hotel::persist
