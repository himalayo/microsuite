// Rooms, kept in RAM like users: what Arcturus's rooms table holds, and who is in each. They last until reboot. While a room is
// occupied (or someone is entering it) it holds its model, shared with other rooms of the same model (hotel/rooms/models.hpp).
//
// Room models are read-only data in Redis, loaded from the database's room_models by scripts/load_room_models.py:
//   room_models   hash name -> "door_x|door_y|door_dir|club_only|heightmap"   (heightmap rows separated by \r\n, as in the database)
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <ranges>
#include <string>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/config.hpp"
#include "hotel/common/states.hpp"
#include "hotel/items/definitions.hpp"
#include "hotel/rooms/events.hpp"
#include "hotel/rooms/sequences.hpp"
#include "hotel/rooms/models.hpp"

namespace hotel {

struct GroupView;  // hotel/rooms/group_view.hpp
struct User;

enum class RoomState : int32_t { Open = 0, Locked = 1, Password = 2, Invisible = 3 };  // Arcturus's RoomState

constexpr int32_t MAXIMUM_ROOMS_USER = 50;  // Arcturus's hotel.users.max.rooms
constexpr int32_t MAXIMUM_ROOMS_HC = 75;    // and hotel.users.max.rooms.hc
constexpr int32_t ROOM_MAX_USERS = 250;     // the most RequestCreateRoom takes
constexpr size_t ROOM_NAME_MIN_CHARS = 3;   // trimmed
constexpr size_t ROOM_NAME_MAX_CHARS = 25;
constexpr size_t ROOM_DESCRIPTION_MAX_CHARS = 128;

// Someone in a room (Arcturus's RoomUnit): a user, or a pet (hotel/pets/), which has no user. Both walk, block tiles and take ids
// alike; what only a user has (rights, chat, idling, effects) is a user's unit's alone, and Room::users() lists just those.
struct RoomUnit {
    int32_t id = 0;  // the room's own numbering, from 0 (Arcturus's unitCounter)
    User* user = nullptr;
    int32_t pet_id = 0;  // a pet's unit: its pet
    int32_t bot_id = 0;  // a bot's unit: its bot (hotel/bots/)
    int32_t riding_pet = 0;  // a user's unit on a horse (hotel/pets/): the horse, which walks with it, a unit lower
    bool is_user() const { return user != nullptr; }
    int32_t x = 0, y = 0;
    double z = 0;  // what it stands on: the tile, or furniture (hotel/rooms/furniture.hpp)
    int32_t head_rotation = 0, body_rotation = 0;
    int32_t rights_level = 0;  // the flatctrl status: Arcturus's RoomRightLevels

    // ---- walking (hotel/rooms/walking.hpp) ----
    // Where the next RoomUserStatus shows the unit: the tile it is stepping from, as Arcturus's previousLocation. Set to x, y, z
    // once the status is sent.
    int32_t prev_x = 0, prev_y = 0;
    double prev_z = 0;
    int32_t goal_x = 0, goal_y = 0;
    std::vector<uint16_t> path;  // tiles (y * width + x) still to walk, the next one last
    // Where a user clicked, until its path is found: in the rooms' background work, or by the next tick (want_to_walk). Until
    // then goal and path are the old ones; whatever stops or sends the unit elsewhere first drops it.
    std::optional<std::pair<int32_t, int32_t>> wanted;
    bool moving = false;         // the "mv" status: stepping from prev to x, y, z
    bool leaving_by_door = false;  // stepped onto the door: out of the room on the next tick, as Arcturus's RoomUnitKick

    // ---- expressions (hotel/rooms/expressions.hpp) ----
    int32_t dance = 0;             // Arcturus's DanceType: 0 none, 1 to 4 the dances (5 is accepted too)
    std::optional<int32_t> sign;   // the "sign" status, shown on the next tick and then dropped
    bool sitting = false;          // the "sit 0.5" status, until the next step
    bool laying = false;           // the "lay 0.5" status of :lay, until the next step
    // Sitting or lying on furniture: the "sit" or "lay" status, with the height of the chair or bed (Arcturus's cycleRoomUnit).
    std::optional<double> furni_sit, furni_lay;
    bool status_changed = false;   // send a RoomUserStatus on the next tick (a turn of the head)
    int32_t idle_ticks = 0;        // room ticks since the user last did something; idle past IDLE_TICKS
    int32_t effect = 0;            // the avatar effect worn, 0 for none (give_effect)
    // Set by staff (the API's SetUnit), as Arcturus's RoomUnit: canWalk (:freeze), fastWalk (:fastwalk), cmdTeleport (:teleport),
    // invisible (:invisible). An invisible unit is not in the users list a newcomer gets.
    bool can_walk = true, fast_walk = false, teleport = false, invisible = false;
    int32_t hand_item = 0;         // what the user carries (a drink, ...), 0 for nothing (hotel/rooms/hand_items.hpp)
    int64_t hand_item_since_s = 0;
    int64_t effect_until_s = 0;    // when it comes off, in seconds on core::now_us()'s clock
    // A pet's statuses (its posture, a gesture), written after the others in this order: what hotel/pets sets them to.
    std::vector<std::pair<std::string, std::string>> statuses;
};

// Furniture placed in a room (Arcturus's items rows with a room_id): saved with the room. Its definition is held only while the room
// is in use (hotel/rooms/furniture.hpp loads them), as the room's model is.
struct RoomItem {
    int32_t id = 0;  // the same ids as inventory items: an item keeps its id between the two
    int32_t owner_id = 0;
    int32_t definition_id = 0;
    items::Definition definition;  // nullptr until loaded, and for an id Redis has no definition for
    int32_t x = 0, y = 0;  // floor items: the tile of the corner nearest (0, 0)
    double z = 0;
    int32_t rotation = 0;  // 0 to 7
    std::string wall_position;  // wall items: ":w=x,y l=x,y r" as the client sends it
    std::string extradata = "0";
    int32_t limited_number = 0, limited_stack = 0;
    int32_t ticks = 0;  // an interaction's countdown, in room ticks (a rolling dice, a spinning wheel); not saved

    bool limited() const { return limited_stack > 0; }
    // What it does by its interaction type (hotel/items/interaction.hpp): only once its definition is there.
    const items::Interaction& interaction() const { return definition->interaction_traits(); }
    bool on_floor() const { return definition && definition->type() != items::FurnitureType::Wall; }
    bool on_wall() const { return definition && definition->type() == items::FurnitureType::Wall; }
};

// The units in a room, in the order they entered, counting its users as they come and go (the navigator sorts by the count, and the
// room tick skips rooms without users). A vector underneath, as RoomItems. A unit's user is set before it is added, and not changed.
class RoomUnits {
public:
    using iterator = std::vector<RoomUnit>::iterator;
    using const_iterator = std::vector<RoomUnit>::const_iterator;

    iterator begin() { return units_.begin(); }
    iterator end() { return units_.end(); }
    const_iterator begin() const { return units_.begin(); }
    const_iterator end() const { return units_.end(); }
    size_t size() const { return units_.size(); }
    bool empty() const { return units_.empty(); }
    RoomUnit& operator[](size_t i) { return units_[i]; }
    const RoomUnit& operator[](size_t i) const { return units_[i]; }
    RoomUnit& back() { return units_.back(); }
    const RoomUnit& back() const { return units_.back(); }
    RoomUnit* data() { return units_.data(); }
    const RoomUnit* data() const { return units_.data(); }
    void reserve(size_t n) { units_.reserve(n); }
    operator std::span<const RoomUnit>() const { return units_; }

    void push_back(RoomUnit unit) {
        users_ += unit.is_user();
        units_.push_back(std::move(unit));
    }
    // Those pred is true of out, the rest keeping their order; how many went.
    template <class Pred>
    size_t erase_if(Pred pred) {
        users_ -= int32_t(std::ranges::count_if(units_, [&pred](const RoomUnit& u) { return u.is_user() && pred(u); }));
        return std::erase_if(units_, pred);
    }
    void clear() {
        units_.clear();
        users_ = 0;
    }
    int32_t user_count() const { return users_; }

private:
    std::vector<RoomUnit> units_;
    int32_t users_ = 0;
};

// A room's placed furniture, in the order placed, and by id. A vector underneath: adding one may move the others, so a pointer or
// reference to an item lasts until the next is added or one is removed. An item's id does not change while it is here.
//
// It also keeps, for hotel/rooms/furniture.hpp's tile queries, the floor items over each tile of the room's map (TileIndex): found
// again, all at once, on the first query after the list or an item's tiles change. Whatever changes an item's x, y, rotation or
// definition must call moved(). version() counts those changes, for whoever keeps something of its own found from the furniture
// (the wired's stacks, hotel/wired/).
class RoomItems {
public:
    struct TileIndex {
        const RoomModel* model = nullptr;  // the map it was found for
        int32_t width = 0, height = 0;
        std::vector<uint32_t> start;  // the tile y * width + x has at[start[tile]] to at[start[tile + 1]]
        std::vector<uint32_t> at;     // positions in the list, in its order
        bool stale = true;
    };

    using iterator = std::vector<RoomItem>::iterator;
    using const_iterator = std::vector<RoomItem>::const_iterator;

    iterator begin() { return items_.begin(); }
    iterator end() { return items_.end(); }
    const_iterator begin() const { return items_.begin(); }
    const_iterator end() const { return items_.end(); }
    size_t size() const { return items_.size(); }
    bool empty() const { return items_.empty(); }
    RoomItem& operator[](size_t i) { return items_[i]; }
    const RoomItem& operator[](size_t i) const { return items_[i]; }
    RoomItem& back() { return items_.back(); }
    const RoomItem& back() const { return items_.back(); }
    void reserve(size_t n) {
        items_.reserve(n);
        by_id_.reserve(n);
    }

    // The item with the id, or nullptr.
    RoomItem* find(int32_t id) {
        const auto it = by_id_.find(id);
        return it == by_id_.end() ? nullptr : &items_[it->second];
    }
    const RoomItem* find(int32_t id) const { return const_cast<RoomItems*>(this)->find(id); }
    bool contains(int32_t id) const { return by_id_.contains(id); }

    // An item's x, y, rotation or definition changed: its tiles are found again before the next tile query.
    void moved() { changed(); }
    TileIndex& tile_index() const { return tiles_; }  // for hotel/rooms/furniture.cpp
    // Goes up whenever an item is added, removed or moved (moved()): equal, nothing of the list or its tiles changed meanwhile.
    uint64_t version() const { return version_; }

    // Last: the item as added, or nullptr when one with its id is here already.
    RoomItem* push_back(RoomItem item);
    // The one with the id out, those after it moving up one; false when there is none.
    bool erase(int32_t id);
    void clear() {
        items_.clear();
        by_id_.clear();
        changed();
    }

private:
    void changed() {
        tiles_.stale = true;
        version_++;
    }

    std::vector<RoomItem> items_;
    std::unordered_map<int32_t, uint32_t> by_id_;  // where each is in items_
    mutable TileIndex tiles_;
    uint64_t version_ = 0;
};

struct Room {
    int32_t id = 0;
    int32_t owner_id = 0;
    std::string owner_name;  // kept here, as Arcturus's rooms.owner_name, so a room shows its owner without looking them up
    std::string name;
    std::string description;
    std::string model;  // a room_models name
    RoomState state = RoomState::Open;
    std::string password;
    int32_t users_max = 25;
    int32_t category = 1;  // a navigator:flatcats id
    int32_t trade_mode = 0;
    int32_t score = 0;
    std::vector<std::string> tags;
    // The rooms table's defaults for what creating a room does not set.
    std::string paper_floor = "0.0";
    std::string paper_wall = "0.0";
    std::string paper_landscape = "0.0";
    // The mood light's presets, as Arcturus's moodlight_data column: "enabled,id,background only,colour,intensity;" each, with
    // enabled and background only as 2 for yes, 1 for no (hotel/items/interactions/moodlight.cpp reads it). Presets 1 to 3.
    std::string moodlight = "2,1,1,#000000,255;2,3,1,#000000,255;2,3,1,#000000,255;";
    // The jukebox's playlist and what it plays (Arcturus's TraxManager; hotel/items/interactions/jukebox.cpp): the disks taken out
    // of their owners' inventories into it, saved with the room; what plays is not.
    struct TraxDisk {
        int32_t id = 0, owner_id = 0, definition_id = 0;
        std::string extradata;
        int32_t limited_number = 0, limited_stack = 0;
        int32_t song_id = 0, length_s = 0;
    };
    struct Trax {
        int32_t jukebox_id = 0;  // the jukebox they are in, 0 for none yet
        std::vector<TraxDisk> disks;
        int32_t playing = -1;  // the disk playing, -1 for none
        int64_t started_s = 0, cycle_started_s = 0;
        int32_t starter_id = 0;  // who started it, for MusicPlayer
    };
    Trax trax;
    // Users walking up to another to hand them what they carry (hotel/rooms/hand_items.hpp), by unit ids.
    struct HandOver {
        int32_t giver = 0, target = 0;
        int32_t goal_x = 0, goal_y = 0;
    };
    std::vector<HandOver> hand_overs;
    // Users walking up to a vending machine, and machines serving (hotel/items/interactions/vending.cpp), by unit and item ids.
    struct VendingWalk {
        int32_t unit = 0, item = 0;
        int32_t goal_x = 0, goal_y = 0;
    };
    std::vector<VendingWalk> vending_walks;
    struct VendingUse {
        int32_t unit = 0, item = 0;
        int32_t ticks = 0;  // room ticks left until it serves (then 1 more until it shows closed); -1 once served
    };
    std::vector<VendingUse> vending_uses;
    int32_t wall_thickness = 0;
    int32_t floor_thickness = 0;
    int32_t wall_height = -1;
    bool hide_wall = false;
    bool allow_pets = false;
    bool allow_pets_eat = false;    // others' pets may eat the room's food (Arcturus's allow_other_pets_eat)
    bool allow_walkthrough = true;  // users walk through each other
    bool staff_pick = false;        // listed in the navigator's Staff Picks (Arcturus's is_staff_picked)
    bool move_diagonally = true;    // units may step diagonally (Arcturus's move_diagonally; :diagonal)
    bool hide_wired = false;        // wired furniture is not shown (Arcturus's hidewired; :hidewired)
    int32_t roller_speed = 4;       // Arcturus's roller_speed (:setspeed): kept and saved; there are no rollers yet
    bool allow_bots_walk = true;    // bots placed from now on walk (Arcturus's allowBotsWalk, :freezebots): not saved
    // The room's own word filter (Arcturus's room_wordfilter): each said is "bobba" in the room's chat, in the order added.
    std::vector<std::string> word_filter;
    // The most words in a room's filter. Each chat line in the room is checked against every one of them.
    static constexpr size_t MAX_FILTER_WORDS = 100;
    int32_t mute_option = 0, kick_option = 0, ban_option = 0;  // who_can_mute, who_can_kick, who_can_ban
    int32_t chat_mode = 0, chat_weight = 1, chat_speed = 1, chat_distance = 50, chat_protection = 2;
    std::vector<int32_t> rights;  // user ids with rights in the room (Arcturus's room_rights), in the order given
    // The room's group (Arcturus's rooms.guild_id), kept by hotel/groups/membership.hpp, which saves it with the group.
    const GroupView* group = nullptr;
    struct Ban {
        int32_t user_id = 0;
        std::string username;
        int64_t end_s = 0;  // Arcturus's room_bans.ends
    };
    std::vector<Ban> bans;  // Arcturus's room_bans; an expired one goes when it is next looked at
    bool muted = false;     // nobody without rights is heard (Arcturus's Room.muted, not saved)
    struct Mute {
        int32_t user_id = 0;
        int64_t end_s = 0;
    };
    std::vector<Mute> mutes;  // Arcturus's mutedHabbos: kept while the hotel runs, not saved
    // In Arcturus's activeRooms, the rooms it has loaded: those of owners online, and any entered or asked about since. Some lists
    // (popular, highest score, tags) and lookups (Arcturus's getRoom) see only these. Not saved.
    bool active = false;
    // Entered since it was last unloaded (Arcturus's Room.loaded): unit ids go on from where they were until it is unloaded, when
    // its owner goes offline with nobody in it. Not saved.
    bool loaded = false;

    RoomItems items;  // placed furniture, in the order placed; at most core::MAX_ROOM_ITEMS

    // ---- while occupied ----
    RoomUnits units;  // in the order they entered
    std::vector<int32_t> loading;  // the users loading it (RoomState::loading_room), by id, until they enter or give up
    int32_t next_unit_id = 0;
    std::shared_ptr<const RoomModel> model_data;  // the model, while it is in use: see release_model_if_unused

    // The units of users, without pets: who is in the room.
    auto users() { return units | std::views::filter(&RoomUnit::is_user); }
    auto users() const { return units | std::views::filter(&RoomUnit::is_user); }
    int32_t user_count() const { return units.user_count(); }
    bool has_users() const { return units.user_count() > 0; }
    RoomUnit* unit_by_id(int32_t id) {
        for (RoomUnit& unit : units)
            if (unit.id == id) return &unit;
        return nullptr;
    }
    RoomUnit* pet_unit(int32_t pet_id) {
        for (RoomUnit& unit : units)
            if (unit.pet_id == pet_id && !unit.is_user()) return &unit;
        return nullptr;
    }
    // Who own a pet the room loaded with (Arcturus's furniOwnerNames, which loading the pets fills too): listed with the
    // furniture's owners, though they own none of it. Until the room is unloaded.
    std::vector<int32_t> pet_owners_shown;
    RoomUnit* unit_of(const User& u) {
        for (RoomUnit& unit : units)
            if (unit.user == &u) return &unit;
        return nullptr;
    }

    // What another module keeps on the room, its own struct: room.module_state<RoomWired>() (hotel/common/states.hpp).
    template <class T>
    T& module_state() {
        return states_.get<T>();
    }
    template <class T>
    const T& module_state() const {
        return states_.get<T>();
    }

private:
    States<Room> states_;
};

class RoomStore {
public:
    // on_change(id) is called after a room is created or removed (hotel/persist saves it from it). Whatever changes a saved field of
    // a room later (its settings) must call changed(room) too.
    explicit RoomStore(std::function<void(int32_t)> on_change = {}) : on_change_(std::move(on_change)) {}
    RoomStore(const RoomStore&) = delete;
    RoomStore& operator=(const RoomStore&) = delete;

    // The new room, with the next id (ids are never reused), or nullptr when the hotel already has core::MAX_ROOMS.
    Room* create(int32_t owner_id, std::string_view owner_name, std::string_view name, std::string_view description, std::string_view model, int32_t category,
                 int32_t users_max, int32_t trade_mode);
    Room* find(int32_t id);
    const Room* find(int32_t id) const;
    // As Arcturus's getRoom: the room only when it is active (see Room::active).
    Room* find_active(int32_t id) {
        Room* r = find(id);
        return r && r->active ? r : nullptr;
    }
    // As its loadRoom: the room, made active.
    Room* load(int32_t id) {
        Room* r = find(id);
        if (r) r->active = true;
        return r;
    }
    bool remove(int32_t id);  // false when there is no such room
    size_t owned_by(int32_t user_id) const;
    // The user's rooms, in the order all() has them: from an index, not a walk through every room. A room's owner_id is set only
    // as it is made (create, or restore and filled in).
    std::vector<Room*> rooms_of(int32_t user_id);
    void changed(const Room& room) {
        if (on_change_) on_change_(room.id);
    }

    // ---- for hotel/persist ----
    // A saved room with its saved id, to fill in; nullptr when the id is taken or not positive. Later ids come after it. No on_change.
    Room* restore(int32_t id);
    int32_t next_id() const { return next_id_; }  // ids below it are used or were
    void reserve_ids(int32_t next) { next_id_ = std::max(next_id_, next); }

    // Every room as a const Room&, oldest first. A room stays where it is until it is removed, so pointers to it last until then.
    auto all() const {
        return rooms_ | std::views::transform([](const std::unique_ptr<Room>& r) -> const Room& { return *r; });
    }
    auto all() {
        return rooms_ | std::views::transform([](std::unique_ptr<Room>& r) -> Room& { return *r; });
    }

    // What happens in the rooms, for the features to hear (hotel/rooms/events.hpp).
    RoomEvents events;
    // The asynchronous bus, drained on the game thread (hotel/rooms/sequences.hpp), and the sequences organised on it: the actions
    // the features take part in. The bus first: the sequences listen to it.
    RoomAsyncEvents async_events;
    ChatSequences chat{async_events};
    WalkSequences walk{async_events};
    RoomBackground background;  // work spread between packets and ticks (hotel/rooms/sequences.hpp)

private:
    std::function<void(int32_t)> on_change_;
    std::vector<std::unique_ptr<Room>> rooms_;
    std::unordered_map<int32_t, Room*> by_id_;  // every room in rooms_, by id: find is asked on most packets in a room
    // Each owner's rooms, in rooms_'s order; built again, all of them, when asked after a restore (its owner is filled in after).
    void reindex_owners_if_stale() const;
    mutable std::unordered_map<int32_t, std::vector<Room*>> by_owner_;
    mutable bool owners_stale_ = false;
    int32_t next_id_ = 1;
};

// Arcturus's Room.compareTo, how every navigator list is ordered: most users first, then the oldest.
inline bool navigator_order(const Room* a, const Room* b) {
    if (a->user_count() != b->user_count()) return a->user_count() > b->user_count();
    return a->id < b->id;
}

// How many rooms the user may own: MAXIMUM_ROOMS_HC while in Habbo Club, MAXIMUM_ROOMS_USER otherwise.
int32_t max_rooms(const User& user, int64_t now_s);

}  // namespace hotel
