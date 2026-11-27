#include "hotel/pets/record.hpp"

#include <cstdint>

#include "hotel/hotel.hpp"
#include "hotel/persist/record.hpp"
#include "hotel/pets/pet.hpp"

namespace hotel {

using namespace record;

void pet_to_record(const Pet& p, cJSON* o) {
    add(o, "owner", p.owner_id);
    add(o, "room", p.room_id);
    add(o, "name", p.name);
    add(o, "type", p.type);
    add(o, "race", p.race);
    add(o, "color", p.color);
    add(o, "experience", p.experience);
    add(o, "energy", p.energy);
    add(o, "happiness", p.happiness);
    add(o, "respect", p.respect);
    add(o, "hunger", p.hunger);
    add(o, "thirst", p.thirst);
    add_time(o, "created", p.created_s);
    add(o, "x", p.x);
    add(o, "y", p.y);
    cJSON_AddNumberToObject(o, "z", p.z);
    add(o, "rotation", p.rotation);
    if (const Horse* h = p.horse()) {
        add(o, "hair_style", h->hair_style);
        add(o, "hair_color", h->hair_color);
        add_bool(o, "saddle", h->saddle);
        add_bool(o, "anyone_can_ride", h->anyone_can_ride);
        add(o, "saddle_definition", h->saddle_definition);
    } else if (const MonsterPlant* m = p.plant()) {
        add(o, "body", m->body);
        add(o, "hue", m->hue);
        add(o, "nose", m->nose);
        add(o, "nose_color", m->nose_color);
        add(o, "eyes", m->eyes);
        add(o, "eyes_color", m->eyes_color);
        add(o, "mouth", m->mouth);
        add(o, "mouth_color", m->mouth_color);
        add_time(o, "death", m->death_s);
        add_bool(o, "can_breed", m->can_breed);
        add_bool(o, "publicly_breedable", m->publicly_breedable);
        add_bool(o, "died", m->died);
    } else if (const Gnome* g = p.gnome()) {
        add(o, "gnome", g->look);
    }
}

void pet_from_record(const Hotel& h, const cJSON* o, Pet& p) {
    p.owner_id = int32(o, "owner", 0);
    p.room_id = int32(o, "room", 0);
    if (p.room_id != 0 && !h.rooms.find(p.room_id)) p.room_id = 0;
    p.name = string(o, "name");
    p.type = int32(o, "type", 0);
    p.race = int32(o, "race", 0);
    p.color = string(o, "color", "FFFFFF");
    p.experience = std::max<int32_t>(0, int32(o, "experience", 0));
    p.energy = std::clamp<int32_t>(int32(o, "energy", 100), 0, p.max_energy());
    p.happiness = std::clamp<int32_t>(int32(o, "happiness", PET_MAX_HAPPINESS), 0, PET_MAX_HAPPINESS);
    p.respect = std::max<int32_t>(0, int32(o, "respect", 0));
    p.hunger = std::clamp<int32_t>(int32(o, "hunger", 0), 0, PET_MAX_NEED);
    p.thirst = std::clamp<int32_t>(int32(o, "thirst", 0), 0, PET_MAX_NEED);
    p.created_s = time_s(o, "created", p.created_s);
    p.x = int32(o, "x", 0);
    p.y = int32(o, "y", 0);
    p.z = real(o, "z", 0);
    p.rotation = std::clamp<int32_t>(int32(o, "rotation", 0), 0, 7);
    p.kind = pet_kind_of(p.type);
    if (Horse* h = p.horse()) {
        h->hair_style = int32(o, "hair_style", -1);
        h->hair_color = int32(o, "hair_color", 0);
        h->saddle = boolean(o, "saddle", false);
        h->anyone_can_ride = boolean(o, "anyone_can_ride", false);
        h->saddle_definition = int32(o, "saddle_definition", 0);
    } else if (MonsterPlant* m = p.plant()) {
        m->body = int32(o, "body", 0);
        m->hue = int32(o, "hue", 0);
        m->nose = int32(o, "nose", 0);
        m->nose_color = int32(o, "nose_color", 0);
        m->eyes = int32(o, "eyes", 0);
        m->eyes_color = int32(o, "eyes_color", 0);
        m->mouth = int32(o, "mouth", 0);
        m->mouth_color = int32(o, "mouth_color", 0);
        m->death_s = time_s(o, "death", 0);
        m->can_breed = boolean(o, "can_breed", false);
        m->publicly_breedable = boolean(o, "publicly_breedable", false);
        m->died = boolean(o, "died", false);
    } else if (auto* g = std::get_if<Gnome>(&p.kind)) {
        g->look = string(o, "gnome");
    }
}

}  // namespace hotel
