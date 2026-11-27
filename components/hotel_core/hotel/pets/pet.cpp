#include "hotel/pets/pet.hpp"

#include <cstdint>
#include <string>
#include <utility>

#include "core/config.hpp"

namespace hotel {

Pet* PetStore::find(int32_t id) {
    const auto it = pets_.find(id);
    return it == pets_.end() ? nullptr : &it->second;
}

const Pet* PetStore::find(int32_t id) const { return const_cast<PetStore*>(this)->find(id); }

std::vector<Pet*> PetStore::inventory_of(int32_t owner_id) {
    std::vector<Pet*> out;
    for (auto& [id, p] : pets_)
        if (p.owner_id == owner_id && p.room_id == 0) out.push_back(&p);
    return out;
}

std::vector<Pet*> PetStore::in_room(int32_t room_id) {
    std::vector<Pet*> out;
    for (auto& [id, p] : pets_)
        if (p.room_id == room_id && room_id != 0) out.push_back(&p);
    return out;
}

size_t PetStore::inventory_size(int32_t owner_id) const {
    size_t n = 0;
    for (const auto& [id, p] : pets_) n += p.owner_id == owner_id && p.room_id == 0;
    return n;
}

Pet* PetStore::create(int32_t owner_id, int32_t type, int32_t race, std::string name, int64_t now_s) {
    if (pets_.size() >= core::MAX_PETS || next_id_ == INT32_MAX) return nullptr;
    Pet& p = pets_[next_id_];
    p.id = next_id_++;
    p.owner_id = owner_id;
    p.type = type;
    p.race = race;
    p.name = std::move(name);
    p.color = "FFFFFF";
    p.created_s = now_s;
    p.kind = pet_kind_of(type);
    if (MonsterPlant* plant = p.plant()) plant->death_s = now_s + MonsterPlant::TIME_TO_LIVE_S;
    changed(p);
    return &p;
}

void PetStore::remove(int32_t id) {
    if (pets_.erase(id) && on_pet_) on_pet_(id);
}

Pet* PetStore::restore(int32_t id) {
    if (id <= 0 || pets_.contains(id) || pets_.size() >= core::MAX_PETS) return nullptr;
    Pet& p = pets_[id];
    p.id = id;
    next_id_ = std::max(next_id_, id + 1);
    return &p;
}

}  // namespace hotel
