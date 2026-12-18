#include "hotel/pets/pet.hpp"

#include <algorithm>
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

void PetStore::index(const Pet& p) const {
    by_owner_[p.owner_id].insert(p.id);
    if (p.room_id != 0) by_room_[p.room_id].insert(p.id);
}

void PetStore::unindex(const Pet& p) const {
    const auto drop = [&p](std::unordered_map<int32_t, Ids>& by, int32_t key) {
        const auto it = by.find(key);
        if (it == by.end()) return;
        it->second.erase(p.id);
        if (it->second.empty()) by.erase(it);
    };
    drop(by_owner_, p.owner_id);
    if (p.room_id != 0) drop(by_room_, p.room_id);
}

void PetStore::reindex_if_stale() const {
    if (!std::exchange(stale_, false)) return;
    by_owner_.clear();
    by_room_.clear();
    for (const auto& [id, p] : pets_) index(p);
}

std::vector<Pet*> PetStore::inventory_of(int32_t owner_id) {
    reindex_if_stale();
    std::vector<Pet*> out;
    if (const auto it = by_owner_.find(owner_id); it != by_owner_.end())
        for (const int32_t id : it->second)
            if (Pet& p = pets_.at(id); p.room_id == 0) out.push_back(&p);
    return out;
}

std::vector<Pet*> PetStore::in_room(int32_t room_id) {
    reindex_if_stale();
    std::vector<Pet*> out;
    if (const auto it = by_room_.find(room_id); room_id != 0 && it != by_room_.end())
        for (const int32_t id : it->second) out.push_back(&pets_.at(id));
    return out;
}

size_t PetStore::inventory_size(int32_t owner_id) const {
    reindex_if_stale();
    const auto it = by_owner_.find(owner_id);
    if (it == by_owner_.end()) return 0;
    return size_t(std::ranges::count_if(it->second, [this](int32_t id) { return pets_.at(id).room_id == 0; }));
}

void PetStore::set_room(Pet& p, int32_t room_id) {
    if (p.room_id == room_id) return;
    if (stale_) {
        p.room_id = room_id;  // indexed with the rest when next asked
        return;
    }
    if (p.room_id != 0) {
        const auto it = by_room_.find(p.room_id);
        if (it != by_room_.end() && it->second.erase(p.id) && it->second.empty()) by_room_.erase(it);
    }
    p.room_id = room_id;
    if (room_id != 0) by_room_[room_id].insert(p.id);
}

bool PetStore::indexes_hold() const {
    reindex_if_stale();
    std::unordered_map<int32_t, Ids> owners, rooms;
    for (const auto& [id, p] : pets_) {
        owners[p.owner_id].insert(id);
        if (p.room_id != 0) rooms[p.room_id].insert(id);
    }
    return owners == by_owner_ && rooms == by_room_;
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
    if (!stale_) index(p);
    changed(p);
    return &p;
}

void PetStore::remove(int32_t id) {
    const auto it = pets_.find(id);
    if (it == pets_.end()) return;
    if (!stale_) unindex(it->second);
    pets_.erase(it);
    if (on_pet_) on_pet_(id);
}

Pet* PetStore::restore(int32_t id) {
    if (id <= 0 || pets_.contains(id) || pets_.size() >= core::MAX_PETS) return nullptr;
    Pet& p = pets_[id];
    p.id = id;
    next_id_ = std::max(next_id_, id + 1);
    stale_ = true;  // its owner and room come after
    return &p;
}

}  // namespace hotel
