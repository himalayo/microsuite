// What every pet of one type shares (Arcturus's PetData, a row of pet_actions with its commands and vocals), from Redis's
// pet_type:<type> hash, which scripts/load_pets.py fills from the database. The hotel keeps a type only while a pet in a room holds it,
// through the PetTypeStore's cache, as the furniture definitions are kept (hotel/items/definitions.hpp). The type's races are read
// by who asks for them (the catalog's palettes), as the cache has no use for them.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/resp.hpp"

namespace hotel {

// Arcturus's PetVocalsType, as pet_vocals names them.
enum class PetVocal : uint8_t {
    GenericHappy, GenericSad, GenericNeutral, Tired, Sleeping, Hungry, Thirsty, LevelUp, Count,
};

struct PetCommandLevel {
    int32_t id = 0, level = 0;  // pet_commands_data's command_id and required_level
};

struct PetType {
    int32_t type = 0;
    std::string name;
    // Statuses it may take for no reason, when happy and when sad (pet_actions' random_actions, happy_actions, tired_actions,
    // which Arcturus splits at ';').
    std::vector<std::string> random_actions, happy_actions, sad_actions;
    std::vector<PetCommandLevel> commands;  // what it can be taught, in pet_commands' order
    int32_t race_count = 0;                 // its races (pet_breeds' rows), which a new pet of the type is one of, or none
    // What it says, by PetVocal: its own, then those for every type (pet_vocals' negative pet_id, Arcturus's generalPetVocals).
    std::array<std::vector<std::string>, size_t(PetVocal::Count)> vocals;

    // The type from an HGETALL of pet_type:<type>; nullptr when the hash is empty or not one.
    static std::shared_ptr<const PetType> parse(int32_t type, const core::resp::Reply& reply);
};

inline std::string pet_type_key(int32_t type) { return "pet_type:" + std::to_string(type); }

class PetTypeStore {
public:
    using Type = std::shared_ptr<const PetType>;
    // ok is false when Redis could not be reached; type is nullptr when it has no such type.
    using Done = std::function<void(bool ok, Type type)>;

    // The cached type, while something holds it; nullptr otherwise.
    Type find(int32_t type) const;
    // The type, from the cache straight away (done runs before fetch returns), or from Redis. False, without calling done, when
    // the Redis queue is full. done runs on the game thread.
    bool fetch(int32_t type, Done done);

private:
    std::unordered_map<int32_t, std::weak_ptr<const PetType>> cache_;
};

}  // namespace hotel
