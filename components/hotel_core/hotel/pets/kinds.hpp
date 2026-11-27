// What some pets are besides a pet (Arcturus's subclasses of Pet, by type, as PetManager.loadPet picks them): a horse (type 15) with
// its mane and saddle, that may be ridden; a monster plant (16), whose look, name and rarity are its parts', that grows, dies and is
// bred; a gnome or leprechaun (26, 27), with a look of its own. Any other type is a plain pet (std::monostate). A pet's kind is
// saved with it, but for who rides a horse and how far a plant has grown, which are worked out again.
#pragma once

#include <cstdint>
#include <string>
#include <variant>

namespace hotel {

inline constexpr int32_t HORSE_TYPE = 15, MONSTER_PLANT_TYPE = 16, GNOME_TYPE = 26, LEPRECHAUN_TYPE = 27;

struct Horse {
    int32_t hair_style = -1, hair_color = 0;
    bool saddle = false;
    bool anyone_can_ride = false;
    int32_t saddle_definition = 0;  // the saddle's furniture, which taking it off gives back
};

struct MonsterPlant {
    static constexpr int64_t GROW_S = 30 * 60;               // Arcturus's growTime
    static constexpr int64_t TIME_TO_LIVE_S = 3 * 24 * 3600;  // timeToLive
    static constexpr int32_t GROWN = 7;

    int32_t body = 0, hue = 0, nose = 0, nose_color = 0, eyes = 0, eyes_color = 0, mouth = 0, mouth_color = 0;
    int64_t death_s = 0;  // on core::now_us()'s clock: dead from then on
    bool can_breed = true;
    bool publicly_breedable = false;
    bool died = false;       // its death was counted (MonsterPlantGardenOfDeath)
    int32_t growth = 0;      // 1 to 7 as it grows, from its age; not saved

    bool dead(int64_t now_s) const { return now_s >= death_s; }
    bool grown() const { return growth == GROWN; }
    bool breedable(int64_t now_s) const { return grown() && can_breed && !dead(now_s); }
    // Arcturus's getRarity: its body's and its colour's, 0 for parts it does not know.
    int32_t rarity() const;
    // Arcturus's getName: its colour's name, then its body's ("Unknownis" for a colour it does not know).
    std::string name() const;
    // Arcturus's getLook: "16 0 FFFFFF 5 0 -1 10 1 body hue 2 mouth colour 3 nose colour 4 eyes colour".
    std::string look() const;
};

struct Gnome {
    std::string look;  // gnome_data: its parts, after "type 0 FFFFFF "
};

using PetKind = std::variant<std::monostate, Horse, MonsterPlant, Gnome>;

// The kind a pet of the type is, as new.
inline PetKind pet_kind_of(int32_t type) {
    switch (type) {
        case HORSE_TYPE: return Horse{};
        case MONSTER_PLANT_TYPE: return MonsterPlant{};
        case GNOME_TYPE:
        case LEPRECHAUN_TYPE: return Gnome{};
        default: return std::monostate{};
    }
}

}  // namespace hotel
