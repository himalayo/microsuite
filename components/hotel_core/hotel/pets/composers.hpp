// Outgoing packets of pets, as Arcturus's pet composers write them, each kind (kinds.hpp) as Arcturus's subclass of Pet has it. Each
// takes what it shows already looked up (the owner's name, the pet's unit, the time), so it knows nothing of the hotel.
#pragma once

#include <cctype>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "hotel/pets/pet.hpp"
#include "hotel/pets/types.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

// Arcturus's Pet.serialize: [int32 id][str name][int32 type][int32 race][str colour] and three zeros; a monster plant's
// (MonsterplantPet.serialize) has its look past "16 0 ", its rarity, its parts and how far it has grown.
inline void write_pet(Writer& w, const Pet& p) {
    if (const MonsterPlant* m = p.plant()) {
        w.i32(p.id).str(p.shown_name()).i32(p.type).i32(p.race).str(m->look().substr(5)).i32(m->rarity());
        w.i32(5).i32(0).i32(-1).i32(10).i32(1).i32(m->body).i32(m->hue).i32(2).i32(m->mouth).i32(m->mouth_color);
        w.i32(3).i32(m->nose).i32(m->nose_color).i32(4).i32(m->eyes).i32(m->eyes_color).i32(m->growth);
        return;
    }
    w.i32(p.id).str(p.name).i32(p.type).i32(p.race).str(p.color).i32(0).i32(0).i32(0);
}

// What a pet looks like (Arcturus's RoomPetComposer): "type race colour" and its parts; a horse's are its mane's (and saddle's), a
// monster plant's and a gnome's their own look.
inline std::string pet_figure(const Pet& p) {
    if (const MonsterPlant* m = p.plant()) return m->look();
    if (const Gnome* g = p.gnome()) return std::to_string(p.type) + " 0 FFFFFF " + g->look;
    std::string out = std::to_string(p.type) + " " + std::to_string(p.race) + " " + p.color + " ";
    if (const Horse* h = p.horse()) {
        const std::string mane = std::to_string(h->hair_style) + " " + std::to_string(h->hair_color);
        return out + (h->saddle ? "3" : "2") + " 2 " + mane + " 3 " + mane + (h->saddle ? " 4 9 0" : "");
    }
    return out + "2 2 -1 0 3 -1 0";
}

// A pet in a room as the room's units show it, with its owner's name, at a time (a monster plant may be dead by then).
struct ShownPet {
    const Pet& pet;
    const RoomUnit& unit;
    std::string_view owner_name;
};

// Pets in the room, as units (Arcturus's RoomPetComposer): the RoomUsers packet, of pets (user type 2).
class RoomPetsComposer : public Composer {
public:
    RoomPetsComposer(std::vector<ShownPet> pets, int64_t now_s)
        : Composer(packets::out::ROOM_USERS), pets_(std::move(pets)), now_s_(now_s) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(pets_.size()));
        for (const ShownPet& s : pets_) {
            const Pet& p = s.pet;
            const MonsterPlant* m = p.plant();
            w.i32(p.id).str(p.shown_name()).str("").str(pet_figure(p)).i32(s.unit.id).i32(s.unit.x).i32(s.unit.y);
            w.str(height_string(s.unit.z)).i32(0).i32(2).i32(p.type).i32(p.owner_id).str(s.owner_name).i32(m ? m->rarity() : 1);
            w.boolean(p.horse() && p.horse()->saddle).boolean(false);
            w.boolean(m && m->can_breed).boolean(!(m && m->grown())).boolean(m && m->dead(now_s_)).boolean(m && m->publicly_breedable);
            w.i32(m ? m->growth : p.level()).str("");
        }
    }
private:
    std::vector<ShownPet> pets_;
    int64_t now_s_;
};

// What the one asking may do with a horse, for its information.
struct Riding {
    bool can_ride = false;  // it has a saddle, and nobody but its owner (who asks) is on it
    bool riding = false;    // who asks is on it
};

// Arcturus's PetInformationComposer. age_days: whole days since the pet was made, as Arcturus counts them (it sends one more).
class PetInformationComposer : public Composer {
public:
    PetInformationComposer(const Pet& p, std::string_view owner_name, int32_t age_days, int64_t now_s, Riding riding = {})
        : Composer(packets::out::PET_INFO), pet_(p), owner_name_(owner_name), age_days_(age_days), now_s_(now_s), riding_(riding) {}
protected:
    void body(Writer& w) const override {
        const Pet& p = pet_;
        const MonsterPlant* m = p.plant();
        const int32_t level = p.level();
        const int32_t goal = level < int32_t(std::size(PET_EXPERIENCES)) + 1 ? PET_EXPERIENCES[level - 1] : p.experience;
        w.i32(p.id).str(p.shown_name());
        if (m) w.i32(m->growth).i32(MonsterPlant::GROWN);
        else w.i32(level).i32(PET_MAX_LEVEL);
        w.i32(p.experience).i32(goal).i32(p.energy_at(now_s_)).i32(p.max_energy_shown());
        w.i32(p.happiness).i32(PET_MAX_HAPPINESS).i32(p.respect).i32(p.owner_id).i32(age_days_ + 1).str(owner_name_);
        w.i32(m ? m->rarity() : 0).boolean(riding_.can_ride).boolean(riding_.riding).i32(0);
        w.i32(p.horse() && p.horse()->anyone_can_ride ? 1 : 0);
        w.boolean(m && m->can_breed).boolean(!(m && m->grown())).boolean(m && m->dead(now_s_)).i32(m ? m->rarity() : 0);
        w.i32(int32_t(MonsterPlant::TIME_TO_LIVE_S));
        w.i32(m ? int32_t(std::max<int64_t>(0, m->death_s - now_s_)) : 0);  // its wellbeing left
        w.i32(m && !m->grown() ? int32_t(std::max<int64_t>(0, MonsterPlant::GROW_S - (now_s_ - p.created_s))) : 0);
        w.boolean(m && m->publicly_breedable);
    }
private:
    const Pet& pet_;
    std::string_view owner_name_;
    int32_t age_days_;
    int64_t now_s_;
    Riding riding_;
};

// A horse's look changed (Arcturus's RoomPetHorseFigureComposer): [int32 unit][int32 pet][int32 type][int32 race][str colour, in
// lower case], its parts, [bool saddle][bool false].
class HorseFigureComposer : public Composer {
public:
    HorseFigureComposer(int32_t unit_id, const Pet& p) : Composer(packets::out::PET_FIGURE_UPDATE), unit_(unit_id), pet_(p) {}
protected:
    void body(Writer& w) const override {
        const Horse h = pet_.horse() ? *pet_.horse() : Horse{};
        std::string colour = pet_.color;
        for (char& ch : colour) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        w.i32(unit_).i32(pet_.id).i32(pet_.type).i32(pet_.race).str(colour);
        if (h.saddle)
            w.i32(2).i32(3).i32(4).i32(9).i32(0).i32(3).i32(h.hair_style).i32(h.hair_color).i32(3).i32(h.hair_style).i32(h.hair_color);
        else
            w.i32(1).i32(2).i32(2).i32(h.hair_style).i32(h.hair_color).i32(3).i32(h.hair_style).i32(h.hair_color);
        w.boolean(h.saddle).boolean(false);
    }
private:
    int32_t unit_;
    const Pet& pet_;
};

// Arcturus's PetStatusUpdateComposer: [int32 unit][int32 anyone may ride] and a monster plant's [bool can breed][bool growing]
// [bool dead][bool publicly breedable].
class PetStatusUpdateComposer : public Composer {
public:
    PetStatusUpdateComposer(int32_t unit_id, const Pet& p, int64_t now_s)
        : Composer(packets::out::PET_STATUS_UPDATE), unit_(unit_id), pet_(p), now_s_(now_s) {}
protected:
    void body(Writer& w) const override {
        const MonsterPlant* m = pet_.plant();
        w.i32(unit_).i32(pet_.horse() && pet_.horse()->anyone_can_ride ? 1 : 0);
        w.boolean(m && m->can_breed).boolean(m && !m->grown()).boolean(m && m->dead(now_s_)).boolean(m && m->publicly_breedable);
    }
private:
    int32_t unit_;
    const Pet& pet_;
    int64_t now_s_;
};

// [int32 item][int32 status][str info]: Arcturus's PetPackageNameValidationComposer, its codes below.
class PetPackageResultComposer : public Composer {
public:
    static constexpr int32_t CLOSE_WIDGET = 0, INVALID_CHARS = 3;
    PetPackageResultComposer(int32_t item_id, int32_t status, std::string info)
        : Composer(packets::out::PET_PACKAGE_RESULT), item_(item_id), status_(status), info_(std::move(info)) {}
protected:
    void body(Writer& w) const override { w.i32(item_).i32(status_).str(info_); }
private:
    int32_t item_, status_;
    std::string info_;
};

// Arcturus's PetTrainingPanelComposer: [int32 pet][int32 n][int32 command]*[int32 n][int32 command]*, every command the type can be
// taught, then those the pet's level is enough for, both by the level they need (a stable sort, as Java's).
class PetTrainingPanelComposer : public Composer {
public:
    PetTrainingPanelComposer(int32_t pet_id, int32_t level, std::span<const PetCommandLevel> commands)
        : Composer(packets::out::PET_TRAINING_PANEL), pet_(pet_id), level_(level), commands_(commands.begin(), commands.end()) {
        std::ranges::stable_sort(commands_, {}, &PetCommandLevel::level);
    }
protected:
    void body(Writer& w) const override {
        w.i32(pet_).i32(int32_t(commands_.size()));
        for (const PetCommandLevel& c : commands_) w.i32(c.id);
        w.i32(int32_t(std::ranges::count_if(commands_, [this](const PetCommandLevel& c) { return level_ >= c.level; })));
        for (const PetCommandLevel& c : commands_)
            if (level_ >= c.level) w.i32(c.id);
    }
private:
    int32_t pet_, level_;
    std::vector<PetCommandLevel> commands_;
};

// The pet was respected (Arcturus's RoomPetRespectComposer, of type 1): [int32 1][int32 100] and the pet.
class PetRespectedComposer : public Composer {
public:
    explicit PetRespectedComposer(const Pet& p) : Composer(packets::out::PET_RESPECTED), pet_(p) {}
protected:
    void body(Writer& w) const override {
        w.i32(1).i32(100);
        write_pet(w, pet_);
    }
private:
    const Pet& pet_;
};

// [int32 pet][int32 unit][int32 gained]: Arcturus's RoomPetExperienceComposer.
class PetExperienceComposer : public Composer {
public:
    PetExperienceComposer(int32_t pet_id, int32_t unit_id, int32_t amount)
        : Composer(packets::out::PET_EXPERIENCE), pet_(pet_id), unit_(unit_id), amount_(amount) {}
protected:
    void body(Writer& w) const override { w.i32(pet_).i32(unit_).i32(amount_); }
private:
    int32_t pet_, unit_, amount_;
};

// [int32 unit][int32 pet][int32 level]: Arcturus's PetLevelUpdatedComposer.
class PetLevelUpdateComposer : public Composer {
public:
    PetLevelUpdateComposer(int32_t unit_id, int32_t pet_id, int32_t level)
        : Composer(packets::out::PET_LEVEL_UPDATE), unit_(unit_id), pet_(pet_id), level_(level) {}
protected:
    void body(Writer& w) const override { w.i32(unit_).i32(pet_).i32(level_); }
private:
    int32_t unit_, pet_, level_;
};

// The pets in one's inventory (Arcturus's InventoryPetsComposer): one fragment of one, [int32 1][int32 1][int32 n] and each pet.
class PetsInventoryComposer : public Composer {
public:
    explicit PetsInventoryComposer(std::vector<const Pet*> pets) : Composer(packets::out::PETS_INVENTORY), pets_(std::move(pets)) {}
protected:
    void body(Writer& w) const override {
        w.i32(1).i32(1).i32(int32_t(pets_.size()));
        for (const Pet* p : pets_) write_pet(w, *p);
    }
private:
    std::vector<const Pet*> pets_;
};

// A pet into one's inventory (Arcturus's AddPetComposer): the pet, and false (not bought just now).
class PetAddedComposer : public Composer {
public:
    explicit PetAddedComposer(const Pet& p) : Composer(packets::out::PET_ADDED), pet_(p) {}
protected:
    void body(Writer& w) const override {
        write_pet(w, pet_);
        w.boolean(false);
    }
private:
    const Pet& pet_;
};

// One int: a pet out of one's inventory (PET_REMOVED), or why a pet could not be placed (PET_PLACING_ERROR, its codes below).
class PetIntComposer : public Composer {
public:
    // Arcturus's PetErrorComposer codes.
    static constexpr int32_t FORBIDDEN_IN_FLAT = 1, MAX_PETS = 2, TILE_NOT_FREE = 3, NO_FREE_TILES = 4;
    PetIntComposer(uint16_t header, int32_t value) : Composer(header), value_(value) {}
protected:
    void body(Writer& w) const override { w.i32(value_); }
private:
    int32_t value_;
};

struct PetRace {
    int32_t race = 0, colour_one = 0, colour_two = 0;
    bool has_colour_one = false, has_colour_two = false;
};

// The races one may buy a pet type in (Arcturus's PetBreedsComposer): [str product][int32 n]([int32 race][int32 colour one]
// [int32 colour two][bool has one][bool has two])*.
class PetPalettesComposer : public Composer {
public:
    PetPalettesComposer(std::string_view product, std::vector<PetRace> races)
        : Composer(packets::out::PET_PALETTES), product_(product), races_(std::move(races)) {}
protected:
    void body(Writer& w) const override {
        w.str(product_).i32(int32_t(races_.size()));
        for (const PetRace& r : races_)
            w.i32(r.race).i32(r.colour_one).i32(r.colour_two).boolean(r.has_colour_one).boolean(r.has_colour_two);
    }
private:
    std::string product_;
    std::vector<PetRace> races_;
};

// [int32 result][str value]: Arcturus's PetNameErrorComposer, its codes below.
class PetNameResultComposer : public Composer {
public:
    static constexpr int32_t OK = 0, TOO_LONG = 1, TOO_SHORT = 2, FORBIDDEN_CHAR = 3;
    PetNameResultComposer(int32_t result, std::string value)
        : Composer(packets::out::PET_NAME_RESULT), result_(result), value_(std::move(value)) {}
protected:
    void body(Writer& w) const override { w.i32(result_).str(value_); }
private:
    int32_t result_;
    std::string value_;
};

}  // namespace hotel
