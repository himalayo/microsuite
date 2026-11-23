#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "core/config.hpp"
#include "core/crypto.hpp"
#include "hotel/common/permissions.hpp"
#include "hotel/inventory/inventory.hpp"
#include "hotel/navigator/state.hpp"

namespace hotel {

struct Room;
struct Connection;
class UserStore;

constexpr int32_t DEFAULT_CURRENCIES[] = {0, 1, 2, 3, 4, 5, 101, 102, 103, 104, 105};

struct Currency {
    int32_t type;
    int32_t amount;
};

// What changed about a user, as bits: what the listeners in hotel/users/user_events.cpp get told after the event that changed it.
namespace changed {
constexpr uint32_t ONLINE = 1u << 0;
constexpr uint32_t IN_ROOM = 1u << 1;
constexpr uint32_t LOOK = 1u << 2;
constexpr uint32_t MOTTO = 1u << 3;
constexpr uint32_t GENDER = 1u << 4;
constexpr uint32_t SAVED = 1u << 5;    // something only saving cares about: credits, currencies, achievements, rank, ...
constexpr uint32_t CREATED = 1u << 6;  // new in the store (UserStore::add)
// What a saved user record holds (hotel/persist): a change to any of these is to be written.
constexpr uint32_t PERSISTED = LOOK | MOTTO | GENDER | SAVED | CREATED;
}  // namespace changed

// A user, by id, to hold across an async step (a Redis query, a posted task) instead of a User& that could be removed meanwhile:
// UserStore::find looks it up again, and gives nullptr once the user is gone. Ids are never reused, so a ref never finds a
// different user.
struct UserRef {
    int32_t id = 0;
    bool operator==(const UserRef&) const = default;
};

// The fields other parts of the hotel react to, and those that are saved (hotel/persist), are private, behind a setter that records
// the change, so none can be changed without the listeners hearing of it. The rest are plain fields until something needs to react
// to them.
struct User {
    User() : inventory(*this) {}
    // The inventory refers back to this User, so a copy or a move would point at the original: users stay in place in UserStore.
    User(const User&) = delete;
    User& operator=(const User&) = delete;

    int32_t id = -1;
    UserRef ref() const { return {id}; }
    const std::string& username() const { return username_; }  // set once, by UserStore::add

    // ---- watched: each setter records what changed, when it did ----
    bool online() const { return online_; }  // true while the user has a /hotel connection
    void set_online(bool v) { set(online_, v, changed::ONLINE); }
    bool in_room() const { return in_room_; }
    void set_in_room(bool v) { set(in_room_, v, changed::IN_ROOM); }
    const std::string& look() const { return look_; }
    void set_look(std::string_view v) { set(look_, v, changed::LOOK); }
    const std::string& motto() const { return motto_; }
    void set_motto(std::string_view v) { set(motto_, v, changed::MOTTO); }
    const std::string& gender() const { return gender_; }  // "M" or "F"
    void set_gender(std::string_view v) { set(gender_, v, changed::GENDER); }
    // For the parts of a user that keep their own state, such as the badges: something saved changed.
    void mark_saved() { mark(changed::SAVED); }
    // What changed since the last call, as changed:: bits, and forgets it: for flush_user_changes.
    uint32_t take_changes() { return std::exchange(changes_, 0); }

    // ---- saved: each setter records changed::SAVED ----
    int32_t home_room() const { return home_room_; }
    void set_home_room(int32_t v) { set(home_room_, v, changed::SAVED); }
    int32_t credits() const { return credits_; }
    void set_credits(int32_t v) { set(credits_, v, changed::SAVED); }
    int32_t pixels() const { return pixels_; }
    void set_pixels(int32_t v) { set(pixels_, v, changed::SAVED); }
    int32_t points() const { return points_; }
    void set_points(int32_t v) { set(points_, v, changed::SAVED); }
    uint32_t respect_points_received() const { return respect_points_received_; }
    void set_respect_points_received(uint32_t v) { set(respect_points_received_, v, changed::SAVED); }
    uint32_t respect_points_given() const { return respect_points_given_; }
    void set_respect_points_given(uint32_t v) { set(respect_points_given_, v, changed::SAVED); }
    uint32_t respect_points_to_give() const { return respect_points_to_give_; }
    void set_respect_points_to_give(uint32_t v) { set(respect_points_to_give_, v, changed::SAVED); }
    uint32_t pet_respect_points_to_give() const { return pet_respect_points_to_give_; }
    void set_pet_respect_points_to_give(uint32_t v) { set(pet_respect_points_to_give_, v, changed::SAVED); }
    bool allow_name_change() const { return allow_name_change_; }
    void set_allow_name_change(bool v) { set(allow_name_change_, v, changed::SAVED); }
    const Rank& rank() const { return *rank_; }
    void set_rank(const Rank& v) { set(rank_, &v, changed::SAVED); }  // an entry of RANKS
    int32_t achievement_score() const { return achievement_score_; }
    void set_achievement_score(int32_t v) { set(achievement_score_, v, changed::SAVED); }

    // Progress in the achievements the user has started, by achievement id (see hotel/users/achievements.hpp).
    struct AchievementProgress {
        int32_t achievement_id;
        int32_t progress;
        bool operator==(const AchievementProgress&) const = default;
    };
    const std::vector<AchievementProgress>& achievements() const { return achievements_; }
    // The user's progress in an achievement, or -1 when they have not started it (Arcturus's getAchievementProgress).
    int32_t achievement_progress(int32_t achievement_id) const {
        for (const AchievementProgress& p : achievements_)
            if (p.achievement_id == achievement_id) return p.progress;
        return -1;
    }
    void set_achievement_progress(int32_t achievement_id, int32_t progress) {
        mark(changed::SAVED);
        for (AchievementProgress& p : achievements_)
            if (p.achievement_id == achievement_id) return void(p.progress = progress);
        achievements_.push_back({achievement_id, progress});
    }

    // Activity points by currency type (Arcturus's users_currency): 0 for a type the user has none of.
    const std::vector<Currency>& currencies() const { return currencies_; }
    int32_t currency(int32_t type) const {
        for (const Currency& c : currencies_)
            if (c.type == type) return c.amount;
        return 0;
    }
    // Adds amount (which may be negative) and returns the new balance, which stops at the int32 limits rather than wrap.
    int32_t add_currency(int32_t type, int32_t amount) {
        mark(changed::SAVED);
        for (Currency& c : currencies_)
            if (c.type == type) return c.amount = int32_t(std::clamp<int64_t>(int64_t(c.amount) + amount, INT32_MIN, INT32_MAX));
        currencies_.push_back({type, amount});
        return amount;
    }
    void set_currency(int32_t type, int32_t amount) {
        mark(changed::SAVED);
        for (Currency& c : currencies_)
            if (c.type == type) {
                c.amount = amount;
                return;
            }
        currencies_.push_back({type, amount});
    }

    core::Digest username_hash{};
    std::vector<int32_t> favorite_rooms;  // room ids
    std::vector<SavedSearch> saved_searches;
    NavigatorWindow navigator_window;
    std::vector<NavigatorListDisplay> navigator_lists;
    bool got_default_saved_searches = false;  // DEFAULT_SAVED_SEARCHES have been added and sent, on the first login since boot
    int64_t club_message_last_modified_s = 0;  // when UserClub was last sent, for its "minutes since last modified"
    int64_t last_private_message_us = 0;       // FriendPrivateMessage's flood limit, as Arcturus's lastChat
    // Room chat's flood control (hotel/rooms/chat.hpp): messages lately, one forgotten every second; times flood muted since
    // boot; when the mute ends.
    int32_t chat_counter = 0;
    int32_t muted_count = 0;
    int64_t mute_end_s = 0;
    // The catalog (hotel/catalog/purchase.hpp): when the last purchase began, for Arcturus's cooldown; and whether one is waiting
    // on Redis, so a second cannot spend the same credits (its isPurchasingFurniture).
    int64_t last_purchase_s = 0;
    bool purchasing = false;
    // The offers bought in the last day, with when, for the daily limits on limited editions (Arcturus's ltdPurchaseLog, which
    // counts every purchase): at most PURCHASE_LOG_MAX, the oldest forgotten first.
    std::vector<std::pair<int32_t, int64_t>> purchase_log;
    // Rooms (hotel/rooms/entry.hpp). room is where the user is, with a unit in room->units; loading_room the room they asked to
    // enter and have not finished entering (Arcturus's loadingRoom), 0 when none.
    Room* room = nullptr;
    int32_t loading_room = 0;
    // The open /hotel connection the user is logged in on (hotel/hotel.hpp), nullptr when offline. Set and cleared with its
    // Connection::user, by hotel.cpp.
    Connection* connection = nullptr;
    std::vector<int32_t> visited_rooms;  // for RoomEntry: rooms of others entered since boot
    inventory::UserInventory inventory;

private:
    friend class UserStore;

    template <class T, class V>
    void set(T& field, const V& v, uint32_t what) {
        if (field == v) return;  // no change, nothing to tell
        field = v;
        mark(what);
    }
    void mark(uint32_t what) {
        if (changes_ == 0) first_change();
        changes_ |= what;
    }
    void first_change();  // tells the store, which has the listeners told once the current event is done

    UserStore* store_ = nullptr;  // the store the user is in: set by UserStore::add
    std::string username_;
    bool online_ = false;
    bool in_room_ = false;
    std::string look_ = "hr-115-42.hd-195-19.ch-3030-82.lg-275-1408.fa-1201.ca-1804-64";
    std::string motto_;
    std::string gender_ = "M";
    int32_t home_room_ = 0;
    int32_t credits_ = 2500;
    int32_t pixels_ = 500;
    int32_t points_ = 10;
    uint32_t respect_points_received_ = 0;
    uint32_t respect_points_given_ = 0;
    uint32_t respect_points_to_give_ = 3;
    uint32_t pet_respect_points_to_give_ = 3;
    bool allow_name_change_ = false;
    const Rank* rank_ = &DEFAULT_RANK;  // never null
    int32_t achievement_score_ = 0;
    std::vector<AchievementProgress> achievements_;
    std::vector<Currency> currencies_;
    uint32_t changes_ = 0;
};

// Every user: made since boot, or loaded from what was saved (hotel/persist). Users stay where they are until removed, so a User&
// (and a User*) is valid until then; to hold one across an async step, keep its UserRef. Not copyable or movable: each user points
// back at its store.
class UserStore {
public:
    // on_change is called on a user's first change since its changes were last taken (User::take_changes), so the listeners can be
    // told once the event is done: the Hotel schedules its flush there (hotel/users/user_events.hpp). A store without one tells
    // nobody.
    explicit UserStore(std::function<void()> on_change = {}) : on_change_(std::move(on_change)) {}
    UserStore(const UserStore&) = delete;
    UserStore& operator=(const UserStore&) = delete;

    User* find(UserRef ref) { return ref.id > 0 ? find_by_id(ref.id) : nullptr; }
    const User* find(UserRef ref) const { return ref.id > 0 ? find_by_id(ref.id) : nullptr; }
    User* find_by_id(int32_t id);
    const User* find_by_id(int32_t id) const;
    User* find_by_username(std::string_view username);

    // The existing user, or a new one with the next id (ids are never reused), marked changed::CREATED.
    User* add(std::string_view username) {
        if (User* usr = this->find_by_username(username)) return usr;
        User* usr = place(count_, username);
        usr->mark(changed::CREATED);
        return usr;
    }
    // A saved user, with their saved id, for hotel/persist to fill in; nullptr when the id or the name is taken, or id is not
    // positive. Later ids come after it. Marks no change.
    User* restore(int32_t id, std::string_view username) {
        if (id <= 0 || find_by_id(id) || find_by_username(username)) return nullptr;
        return place(id, username);
    }
    // The id the next new user gets; ids below it are used or were. Saved with the users, so a removed user's id is not reused
    // after a restart.
    uint32_t next_id() const { return count_; }
    void reserve_ids(uint32_t next) { count_ = std::max(count_, next); }

    // Forgets the user. Only once nothing else points at them: false, removing nothing, while they are in or entering a room or
    // logged in on a connection, or when there is no such user. hotel::remove_user unlinks them first.
    bool remove(UserRef ref);

    size_t size() const { return slots_.size(); }
    auto begin() { return slots_.begin(); }
    auto end() { return slots_.end(); }
    auto begin() const { return slots_.begin(); }
    auto end() const { return slots_.end(); }

private:
    friend struct User;

    User* place(uint32_t id, std::string_view username) {
        User* usr = &slots_.emplace_back();
        usr->store_ = this;
        usr->id = int32_t(id);
        count_ = std::max(count_, id + 1);
        usr->username_hash = core::sha256(username);
        usr->username_ = std::string(username.data(), username.size());
        usr->club_message_last_modified_s = core::now_us() / core::US_PER_S;  // as Arcturus starts it, when the user is loaded
        return usr;
    }

    uint32_t count_ = 1;
    std::function<void()> on_change_;
    // A list adds and removes users without moving the others, so every other User& stays valid, and User needs no move.
    std::list<User> slots_;
};

inline void User::first_change() {
    if (store_ && store_->on_change_) store_->on_change_();
}

}  // namespace hotel
