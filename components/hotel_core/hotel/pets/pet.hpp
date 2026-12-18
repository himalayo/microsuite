// A pet (Arcturus's Pet, a row of users_pets): its owner, where it is (a room, or its owner's inventory), what it is (type, race,
// colour), how it is doing (experience, energy, happiness, hunger, thirst) and the respect it was given. Every pet of the hotel is in
// the PetStore, saved by hotel/persist; a pet in a room has a unit there too (hotel/rooms/rooms.hpp's RoomUnit, with its pet_id), and
// what it is doing while there (PetLife), which is not saved. Horses, monster plants and gnomes have more (PetKind, kinds.hpp).
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "hotel/pets/kinds.hpp"
#include "hotel/pets/types.hpp"

namespace hotel {

// The experience each level ends at (Arcturus's PetManager.experiences): level 1 up to 100, ... level 19 up to 51900, then 20.
inline constexpr int32_t PET_EXPERIENCES[] = {100, 200, 400, 600, 900, 1300, 1800, 2400, 3200, 4300,
                                              5700, 7600, 10100, 13300, 17500, 23000, 30200, 39600, 51900};
inline constexpr int32_t PET_MAX_LEVEL = 20;
inline constexpr int32_t PET_MAX_HAPPINESS = 100;
inline constexpr int32_t PET_MAX_NEED = 100;  // hunger and thirst

// Arcturus's PetManager.getLevel: the first level whose end is past the experience.
constexpr int32_t pet_level(int32_t experience) {
    for (int32_t i = 0; i < int32_t(std::size(PET_EXPERIENCES)); i++)
        if (PET_EXPERIENCES[i] > experience) return i + 1;
    return PET_MAX_LEVEL;
}
constexpr int32_t pet_max_energy(int32_t level) { return level * 100; }

// What a pet in a room is doing (Arcturus's PetTasks). Free is what it starts with; Unset (Arcturus's null) what it has once it wakes
// up: only then does it lose a posture it was given (clear_posture). Ridden: a horse with someone on it.
enum class PetTask : uint8_t { Free, Unset, Down, Ridden };

// A pet's life in a room, on the seconds of core::now_us()'s clock, from when its unit was made (Arcturus's Pet fields, set when it
// was loaded or placed). Not saved: a pet back in a room starts it again.
struct PetLife {
    std::shared_ptr<const PetType> type;  // once fetched (hotel/pets/types.hpp); the pet does nothing of its own until then
    PetTask task = PetTask::Free;
    int64_t walk_after_s = 0;        // walks somewhere once past this (Arcturus's walkTimeOut)
    int64_t gesture_at_s = 0;        // its last gesture
    int64_t posture_after_s = 0;     // its posture is cleared past a second after this
    int64_t random_action_at_s = 0;  // its last random action, or when it may next have one
    int64_t chat_after_s = 0;        // says something once this is reached
    int64_t sad_at_s = 0;            // its happiness last went down while walking
    int32_t idle_command_ticks = 0;  // ticks since it was given a command
};

struct Pet {
    int32_t id = 0;
    int32_t owner_id = 0;
    int32_t room_id = 0;  // 0: in its owner's inventory. Changed only by PetStore::set_room, which keeps its index
    std::string name;
    int32_t type = 0, race = 0;
    std::string color;  // "FFFFFF"
    int32_t experience = 0, energy = 100, happiness = PET_MAX_HAPPINESS, respect = 0;
    int32_t hunger = 0, thirst = 0;
    int64_t created_s = 0;  // on core::now_us()'s clock
    // Where it stands in its room, as saved (Arcturus's x, y, z, rot); its unit has where it is now.
    int32_t x = 0, y = 0;
    double z = 0;
    int32_t rotation = 0;
    PetKind kind;  // pet_kind_of(type)
    PetLife life;

    Horse* horse() { return std::get_if<Horse>(&kind); }
    const Horse* horse() const { return std::get_if<Horse>(&kind); }
    MonsterPlant* plant() { return std::get_if<MonsterPlant>(&kind); }
    const MonsterPlant* plant() const { return std::get_if<MonsterPlant>(&kind); }
    const Gnome* gnome() const { return std::get_if<Gnome>(&kind); }
    // Its name as shown: a monster plant's is its parts'.
    std::string shown_name() const { return plant() ? plant()->name() : name; }
    // Arcturus's getEnergy and getMaxEnergy: a monster plant's is the time it has left to live (100 once dead).
    int32_t energy_at(int64_t now_s) const {
        if (const MonsterPlant* p = plant()) return p->dead(now_s) ? 100 : int32_t(p->death_s - now_s);
        return energy;
    }
    int32_t max_energy_shown() const { return plant() ? int32_t(MonsterPlant::TIME_TO_LIVE_S) : max_energy(); }

    int32_t level() const { return pet_level(experience); }
    int32_t max_energy() const { return pet_max_energy(level()); }
    void add_energy(int32_t n) { energy = std::clamp<int32_t>(energy + n, 0, max_energy()); }
    void add_happiness(int32_t n) { happiness = std::clamp<int32_t>(happiness + n, 0, PET_MAX_HAPPINESS); }
};

class PetStore {
public:
    // on_pet(id) after a pet is made, changed or removed; hotel/persist saves it from it.
    explicit PetStore(std::function<void(int32_t)> on_pet = {}) : on_pet_(std::move(on_pet)) {}
    PetStore(const PetStore&) = delete;
    PetStore& operator=(const PetStore&) = delete;

    Pet* find(int32_t id);
    const Pet* find(int32_t id) const;
    // The owner's pets in their inventory, and the pets in a room, by id: from the indexes below, not a walk through every pet.
    std::vector<Pet*> inventory_of(int32_t owner_id);
    std::vector<Pet*> in_room(int32_t room_id);
    size_t inventory_size(int32_t owner_id) const;
    // The pet into the room, or with 0 out of any into its owner's inventory. A pet's room_id is changed only so, or the indexes
    // above are wrong; its owner_id only as it is made (create, or restore and filled in).
    void set_room(Pet& p, int32_t room_id);
    // A new pet of the type, numbered next, its kind's as new; nullptr when the pets are as many as they may be.
    Pet* create(int32_t owner_id, int32_t type, int32_t race, std::string name, int64_t now_s);
    // The pet gone for good; on_pet tells of it, finding none.
    void remove(int32_t id);
    void changed(const Pet& p) {
        if (on_pet_) on_pet_(p.id);
    }
    size_t size() const { return pets_.size(); }

    // ---- for hotel/persist ----
    // A saved pet made again with its saved id, to fill in; nullptr when the id is taken or not positive, or the pets are as many as
    // they may be (core::MAX_PETS).
    Pet* restore(int32_t id);
    int32_t next_id() const { return next_id_; }
    void reserve_ids(int32_t next) { next_id_ = std::max(next_id_, next); }

    // ---- for the tests ----
    // Whether the indexes hold what a walk through every pet finds.
    bool indexes_hold() const;

private:
    using Ids = std::set<int32_t>;  // in id order, as the pets themselves
    void index(const Pet& p) const;
    void unindex(const Pet& p) const;
    void reindex_if_stale() const;

    std::function<void(int32_t)> on_pet_;
    std::map<int32_t, Pet> pets_;
    int32_t next_id_ = 1;
    // Each owner's pets, wherever they are, and each room's (room 0 has none). Built again, all of them, when asked after a restore:
    // a restored pet is filled in after it is made.
    mutable std::unordered_map<int32_t, Ids> by_owner_, by_room_;
    mutable bool stale_ = false;
};

// Someone walking up to a pet: to respect it (Arcturus's RoomUnitWalkToLocation), which they do once there, and once they stop short
// or walk somewhere else; or to ride it (RoomUnitRidePet), which they do once next to it, unless they walk somewhere else.
struct PetWalkUp {
    enum class To : uint8_t { Respect, Ride };
    To to = To::Respect;
    int32_t room_id = 0, user_id = 0, pet_id = 0;
    int32_t x = 0, y = 0;  // where to
};

// The hotel's pets (Hotel::pets): every pet, the types those in rooms hold, and who is walking up to one (one walk each).
struct Pets {
    explicit Pets(std::function<void(int32_t)> on_pet = {}) : store(std::move(on_pet)) {}
    PetStore store;
    PetTypeStore types;
    std::vector<PetWalkUp> walks_up;
};

}  // namespace hotel
