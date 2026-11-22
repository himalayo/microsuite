#pragma once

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
}  // namespace changed

// A user, by id, to hold across an async step (a Redis query, a posted task) instead of a User& that could be removed meanwhile:
// UserStore::find looks it up again, and gives nullptr once the user is gone. Ids are never reused, so a ref never finds a
// different user.
struct UserRef {
    int32_t id = 0;
    bool operator==(const UserRef&) const = default;
};

// The fields other parts of the hotel react to are private, behind a setter that records the change, so none can be changed without
// the listeners hearing of it. The rest are plain fields until something needs to react to them.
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
    // What changed since the last call, as changed:: bits, and forgets it: for flush_user_changes.
    uint32_t take_changes() { return std::exchange(changes_, 0); }

    core::Digest username_hash{};
    int32_t home_room = 0;
    int32_t credits = 2500;
    int32_t pixels = 500;
    int32_t points = 10;
    uint32_t respect_points_received = 0;
    uint32_t respect_points_given = 0;
    uint32_t respect_points_to_give = 3;
    uint32_t pet_respect_points_to_give = 3;
    bool allow_name_change = false;
    const Rank* rank = &DEFAULT_RANK;  // an entry of RANKS, never null
    int32_t achievement_score = 0;
    // Progress in the achievements the user has started, by achievement id (see hotel/users/achievements.hpp).
    struct AchievementProgress {
        int32_t achievement_id;
        int32_t progress;
    };
    std::vector<AchievementProgress> achievements;
    // The user's progress in an achievement, or -1 when they have not started it (Arcturus's getAchievementProgress).
    int32_t achievement_progress(int32_t achievement_id) const {
        for (const AchievementProgress& p : achievements)
            if (p.achievement_id == achievement_id) return p.progress;
        return -1;
    }
    void set_achievement_progress(int32_t achievement_id, int32_t progress) {
        for (AchievementProgress& p : achievements)
            if (p.achievement_id == achievement_id) return void(p.progress = progress);
        achievements.push_back({achievement_id, progress});
    }

    // Activity points by currency type (Arcturus's users_currency): 0 for a type the user has none of.
    std::vector<Currency> currencies;
    int32_t currency(int32_t type) const {
        for (const Currency& c : currencies)
            if (c.type == type) return c.amount;
        return 0;
    }
    // Adds amount (which may be negative) and returns the new balance.
    int32_t add_currency(int32_t type, int32_t amount) {
        for (Currency& c : currencies)
            if (c.type == type) return c.amount += amount;
        currencies.push_back({type, amount});
        return amount;
    }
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
    uint32_t changes_ = 0;
};

// Every user since boot. Users stay where they are until removed, so a User& (and a User*) is valid until then; to hold one across an
// async step, keep its UserRef. Not copyable or movable: each user points back at its store.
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

    // The existing user, or a new one with the next id (ids are never reused).
    User* add(std::string_view username) {
        User* usr = this->find_by_username(username);
        if (usr) return usr;
        usr = &slots_.emplace_back();
        usr->store_ = this;
        usr->id = this->count_;
        this->count_++;
        usr->username_hash = core::sha256(username);
        usr->username_ = std::string(username.data(), username.size());
        usr->club_message_last_modified_s = core::now_us() / core::US_PER_S;  // as Arcturus starts it, when the user is loaded
        return usr;
    }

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

    uint32_t count_ = 1;
    std::function<void()> on_change_;
    // A list adds and removes users without moving the others, so every other User& stays valid, and User needs no move.
    std::list<User> slots_;
};

inline void User::first_change() {
    if (store_ && store_->on_change_) store_->on_change_();
}

}  // namespace hotel
