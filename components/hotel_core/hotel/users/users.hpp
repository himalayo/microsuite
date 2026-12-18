#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <unordered_map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "core/config.hpp"
#include "core/crypto.hpp"
#include "hotel/common/permissions.hpp"
#include "hotel/inventory/inventory.hpp"
#include "hotel/rooms/group_view.hpp"
#include "hotel/rooms/state.hpp"
#include "hotel/common/states.hpp"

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
constexpr uint32_t CREATED = 1u << 6;   // new in the store (UserStore::add)
constexpr uint32_t USERNAME = 1u << 7;  // renamed (UserStore::rename)
// What a saved user record holds (hotel/persist): a change to any of these is to be written.
constexpr uint32_t PERSISTED = LOOK | MOTTO | GENDER | SAVED | CREATED | USERNAME;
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

    // The respect a user starts with to give (Arcturus's hotel.daily.respect, 3 in its data).
    static constexpr uint32_t DAILY_RESPECT = 3;

    int32_t id = -1;
    UserRef ref() const { return {id}; }
    const std::string& username() const { return username_; }  // set by UserStore: add, restore and rename

    // ---- watched: each setter records what changed, when it did ----
    bool online() const { return online_; }  // true while the user has a /hotel connection
    // Logging in or out is also when the user was last online (Arcturus's last_online), which is saved.
    void set_online(bool v) {
        if (v && !online_) online_before_s = last_online_s;
        last_online_s = core::now_us() / core::US_PER_S;
        set(online_, v, changed::ONLINE);
        mark_saved();
    }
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
    // Credits given (or taken, when negative), held to what an int32 holds rather than wrapping round: the new balance.
    int32_t add_credits(int64_t amount) {
        set_credits(int32_t(std::clamp<int64_t>(int64_t(credits_) + amount, INT32_MIN, INT32_MAX)));
        return credits_;
    }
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

    struct RoomVisit {
        int32_t room_id = 0;
        int64_t at_s = 0;
    };
    // The rooms the user entered last, each once, newest last, at most MAX_ROOM_VISITS (Arcturus's room_enter_log, which
    // hotel.room.enter.logs keeps: the navigator's visited rooms are read from it).
    std::vector<RoomVisit> room_visits;
    static constexpr size_t MAX_ROOM_VISITS = 25;
    bool nux = false;  // the new-user tour has begun (Arcturus's users_settings.nux): its first help bubble, in one's own room
    // The tour's next step this session (hotel/users/tour.hpp), from 1; and whether it had begun when the user logged in, for its
    // lobby offer (Arcturus's nuxStep and nuxReward, which it loads at every login). Not saved.
    int32_t nux_step = 1;
    bool nux_reward = false;
    // Where the user stands on each talent track (hotel/users/talents.hpp), by TalentTrack: the last level reached, -1 before the
    // first (Arcturus's users_settings.talent_track_citizenship_level and talent_track_helpers_level). Saved: mark_saved().
    int32_t talent_levels[2] = {-1, -1};
    // The secret crafting recipes this user has crafted, by id (Arcturus's users_recipes): shown at the altars from then on. Saved.
    std::vector<int32_t> crafting_recipes;
    // The rooms this user has liked, by id (Arcturus's room_votes): once each. Saved.
    std::vector<int32_t> voted_rooms;
    bool voted_for(int32_t room_id) const { return std::ranges::find(voted_rooms, room_id) != voted_rooms.end(); }
    int64_t last_trade_s = 0;  // when the user last opened a trade, or logged in (Arcturus's lastTradeTimestamp); not saved
    uint32_t queries_waiting = 0;  // Redis queries made for the user (query_for) not answered yet; not saved
    bool can_trade = true;  // Arcturus's can_trade: false while trade locked (:tradelock, a mod tool trade lock); saved
    bool perk_trade = false;  // the TRADE perk, from the citizenship track (Arcturus's perk_trade), for hotel.trading.requires.perk
    // What the client keeps for the user (hotel/users/settings.hpp), as Arcturus's users_settings columns of the same names.
    struct ClientSettings {
        int32_t volume_system = 100, volume_furni = 100, volume_trax = 100;
        bool old_chat = false, block_room_invites = false, block_camera_follow = false;
        int32_t ui_flags = 1;
        int32_t chat_color = 0;  // the chat bubble chosen
        bool ignore_bots = false, ignore_pets = false;  // bots' and pets' chat not heard (:mutebots, :mutepets)
    } settings;
    // When the account was made and when the user last logged in or out, in seconds on core::now_us()'s clock (negative before this
    // run): Arcturus's account_created and last_online, for profiles.
    int64_t created_s = 0;
    int64_t last_online_s = 0;
    int64_t online_before_s = 0;  // last_online_s as this login found it (not saved): for the login streak
    // Arcturus's login_streak: days in a row the user has logged in, for the Login achievement (hotel/users/achievement_rules.cpp).
    int32_t login_streak = 0;
    // Achievement progress made while the user was offline, by achievement name (Arcturus's users_achievements_queue): made once
    // their client names them (UserNamed). Saved; changes call mark_saved.
    std::vector<std::pair<std::string, int32_t>> achievement_queue;
    std::string name_checked;  // the last name found free for the user to change to (Arcturus's changeNameChecked); not saved
    // The users this one ignores, by id, in the order ignored (Arcturus's users_ignored): their room chat is not sent to this user.
    std::vector<int32_t> ignored;
    bool ignores(const User& other) const { return std::ranges::find(ignored, other.id) != ignored.end(); }
    int64_t club_message_last_modified_s = 0;  // when UserClub was last sent, for its "minutes since last modified"
    // FriendPrivateMessage's flood limit, as Arcturus's lastChat; INT64_MIN until the first, as core::now_us() counts from the start
    int64_t last_private_message_us = INT64_MIN;
    // What another module keeps on the user, its own struct: user.module_state<UserNavigator>() (hotel/common/states.hpp).
    template <class T>
    T& module_state() {
        return states_.get<T>();
    }
    template <class T>
    const T& module_state() const {
        return states_.get<T>();
    }
    // The group whose badge the user wears (Arcturus's users_settings.guild_id), one they are in: set by hotel/groups/membership.hpp.
    const GroupView* favourite_group = nullptr;
    // Where the user is (hotel/rooms/entry.hpp), with a unit in room->units; nullptr when in no room. What else rooms keep of the
    // user is room_state.
    Room* room = nullptr;
    UserRoomState room_state;  // hotel/rooms/state.hpp
    // The open /hotel connection the user is logged in on (hotel/hotel.hpp), nullptr when offline. Set and cleared with its
    // Connection::user, by hotel.cpp.
    Connection* connection = nullptr;
    inventory::UserInventory inventory;

    // Who the user was wiped from memory (core/wipe.hpp): their name and its hash, look, motto, and what they wrote on their
    // furniture and outfits. UserStore::remove, just before it lets go of them.
    void wipe();

private:
    friend class UserStore;

    States<User> states_;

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
    uint32_t respect_points_to_give_ = DAILY_RESPECT;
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
    // What the store asks the hotel about names, and tells it. Each may be left empty.
    struct Naming {
        // Whether a name is taken outside the store (by a login account), so no user may take it.
        std::function<bool(std::string_view name)> reserved;
        // Whether the user may be renamed at all (their login can follow them to the new name).
        std::function<bool(const User& user)> may_rename;
        // Called once a user is renamed, with the name they had: the Hotel publishes UserRenamed.
        std::function<void(User& user, std::string_view old_name)> renamed;
    };

    // on_change is called on a user's first change since its changes were last taken (User::take_changes), so the listeners can be
    // told once the event is done: the Hotel schedules its flush there (hotel/users/user_events.hpp). A store without one tells
    // nobody.
    explicit UserStore(std::function<void()> on_change = {}, Naming naming = {})
        : on_change_(std::move(on_change)), naming_(std::move(naming)) {}
    UserStore(const UserStore&) = delete;
    UserStore& operator=(const UserStore&) = delete;

    User* find(UserRef ref) { return ref.id > 0 ? find_by_id(ref.id) : nullptr; }
    const User* find(UserRef ref) const { return ref.id > 0 ? find_by_id(ref.id) : nullptr; }
    User* find_by_id(int32_t id);
    const User* find_by_id(int32_t id) const;
    User* find_by_username(std::string_view username);  // exactly so, case and all
    // The users whose names start with prefix, in any case, in no particular order: from the name index, not a walk through every
    // user. prefix must be lower case.
    std::vector<User*> with_name_prefix(std::string_view prefix);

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
    // Whether name may be taken by a user: a valid username (core::valid_username), no user's ignoring case (but except's), and not
    // reserved.
    bool name_available(std::string_view name, const User* except = nullptr) const;

    // Whether the user may be renamed at all (Naming::may_rename).
    bool may_rename(const User& user) const { return !naming_.may_rename || naming_.may_rename(user); }

    enum class Renamed { ok, not_allowed, invalid, taken };
    // The user is called name from now on, marked changed::USERNAME, and Naming::renamed told. not_allowed when may_rename says no; only the case of their own name may change without it being available. Names are owned here: nothing else renames
    // a user.
    Renamed rename(User& user, std::string_view name);

    // The id the next new user gets; ids below it are used or were. Saved with the users, so a removed user's id is not reused
    // after a restart.
    uint32_t next_id() const { return count_; }
    void reserve_ids(uint32_t next) { count_ = std::max(count_, next); }

    // Forgets the user. Only once nothing else points at them: false, removing nothing, while they are in or entering a room or
    // logged in on a connection, or when there is no such user. hotel::remove_user unlinks them first.
    bool remove(UserRef ref);

    // The ids of the users changed since this was last called, in the order of their first change: each at least once (again when
    // their changes were taken meanwhile, and they changed again), and maybe one removed since. hotel/users/user_events.hpp takes their
    // changes from these, rather than looking at every user for some.
    std::vector<int32_t> take_changed() { return std::exchange(changed_, {}); }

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
        by_id_[usr->id] = usr;
        count_ = std::max(count_, id + 1);
        usr->username_ = std::string(username.data(), username.size());
        index_name(*usr);
        usr->club_message_last_modified_s = core::now_us() / core::US_PER_S;  // as Arcturus starts it, when the user is loaded
        usr->created_s = usr->last_online_s = core::now_us() / core::US_PER_S;  // a saved user's are restored after
        return usr;
    }

    uint32_t count_ = 1;
    std::function<void()> on_change_;
    std::vector<int32_t> changed_;  // see take_changed
    Naming naming_;
    // A list adds and removes users without moving the others, so every other User& stays valid, and User needs no move.
    std::list<User> slots_;
    // Each user by id: find_by_id is asked for on every hop of a chat line or a walk (their sequences carry ids, not references),
    // and a walk down the list costs a cache miss a user.
    std::unordered_map<int32_t, User*> by_id_;
    // Each user by their name in lower case (text::lowered), sorted: names are taken in any case, and searched for by prefix. Kept by
    // place, rename and remove, the only ones to change a name.
    void index_name(User& u);
    void unindex_name(const User& u);
    std::multimap<std::string, User*, std::less<>> by_name_;
};

inline void User::first_change() {
    if (!store_) return;
    store_->changed_.push_back(id);
    if (store_->on_change_) store_->on_change_();
}

}  // namespace hotel
