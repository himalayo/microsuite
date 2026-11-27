// Monster plants (Arcturus's MonsterplantPet): they grow for half an hour and live three days unless treated, are revived,
// fertilised and made breedable again with products, are bred for seeds, and once dead are composted.
#include <cmath>
#include <span>
#include <string>
#include <string_view>

#include "hotel/common/random.hpp"
#include "hotel/hotel.hpp"
#include "hotel/items/definitions.hpp"
#include "hotel/pets/pets.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/furniture.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

User* online_owner(Hotel& h, const Pet& pet) {
    User* owner = h.users.find_by_id(pet.owner_id);
    return owner && owner->online() ? owner : nullptr;
}

// Who owns the plant and is in its room (Arcturus's room.getHabbo(userId)).
User* owner_in(Hotel& h, Room& room, const Pet& pet) {
    User* owner = h.users.find_by_id(pet.owner_id);
    return owner && owner->room == &room ? owner : nullptr;
}

bool grows(const RoomUnit& unit) {
    return std::ranges::any_of(unit.statuses, [](const auto& s) { return s.first.starts_with("grw"); });
}

// What a product did to the plant, shown (PetUseItemEvent's revival, fertiliser and rebreeding): the plant with the gesture, the
// product gone from the room, the plant's state, the product's tiles; then the gesture goes.
void used_on(Hotel& h, Room& room, RoomItem& item, const Pet& pet, RoomUnit& unit) {
    const RoomItem gone = take_item(h, room, item.id);
    send_room(room, FloorItemRemovedComposer{gone});
    send_unit_status(room, unit);
    send_room(room, PetStatusUpdateComposer{unit.id, pet, pet_now_s()});
    if (room.model_data) update_tiles(room, map_tiles_of(room, item_rect(gone)));
    remove_pet_status(unit, "gst");
}

}  // namespace

bool cycle_plant(Hotel& h, Room&, RoomUnit& unit, Pet& pet, int64_t t) {
    MonsterPlant& m = *pet.plant();
    if (m.dead(t)) {
        if (!m.died) {
            m.died = true;
            h.pets.store.changed(pet);
            if (User* owner = online_owner(h, pet)) progress_achievement_named(h, *owner, "MonsterPlantGardenOfDeath", 1);
        }
        if (unit.statuses.size() == 1 && unit.statuses[0].first == "rip") return false;
        unit.statuses.clear();
        unit.statuses.emplace_back("rip", "");
        return true;
    }
    bool update = false;
    const int64_t age = t - pet.created_s + 1;
    if (age >= MonsterPlant::GROW_S) {
        m.growth = MonsterPlant::GROWN;
        if (grows(unit)) {
            unit.statuses.clear();
            update = true;
        }
    } else if (const auto g = int32_t(std::ceil(double(age) / (double(MonsterPlant::GROW_S) / MonsterPlant::GROWN))); g > m.growth) {
        m.growth = g;
        unit.statuses.clear();
        unit.statuses.emplace_back("grw" + std::to_string(g), "");
        update = true;
    }
    return update;
}

bool use_on_plant(Hotel& h, Room& room, User& u, RoomItem& item, Pet& pet, RoomUnit& unit) {
    MonsterPlant& m = *pet.plant();
    const std::string& name = item.definition->name();
    const int64_t t = pet_now_s();
    if (name == "mnstr_revival") {
        if (!m.dead(t)) return false;
        m.death_s = t + MonsterPlant::TIME_TO_LIVE_S;
        m.died = false;
        unit.statuses.clear();
        set_pet_status(unit, "gst", "rev");
        h.pets.store.changed(pet);
        used_on(h, room, item, pet, unit);
        progress_achievement_named(h, u, "MonsterPlantHealer", 1);
        return true;
    }
    if (name == "mnstr_fert") {
        if (m.grown()) return false;
        pet.created_s -= MonsterPlant::GROW_S;
        unit.statuses.clear();
        cycle_plant(h, room, unit, pet, t);
        set_pet_status(unit, "gst", "spd");
        set_pet_status(unit, "grw" + std::to_string(m.growth), "");
        h.pets.store.changed(pet);
        used_on(h, room, item, pet, unit);
        cycle_plant(h, room, unit, pet, t);
        return true;
    }
    if (name.starts_with("mnstr_rebreed")) {
        const int32_t rarity = m.rarity();
        const bool fits = (name == "mnstr_rebreed" && rarity <= 5) || (name == "mnstr_rebreed_2" && rarity >= 6 && rarity <= 8) ||
                          (name == "mnstr_rebreed_3" && rarity >= 9);
        if (!m.grown() || m.can_breed || !fits) return false;
        m.can_breed = true;
        unit.statuses.clear();
        set_pet_status(unit, "gst", "reb");
        h.pets.store.changed(pet);
        used_on(h, room, item, pet, unit);
        return true;
    }
    return false;
}

// [int32 pet]: Arcturus's ToggleMonsterplantBreedableEvent, by the plant's owner: whether others may breed it. (Arcturus sets it to
// what it was, so it never changes there.)
bool on_toggle_plant_breeding(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    if (!pet || pet->owner_id != c.user->id || !pet->plant()) return true;
    pet->plant()->publicly_breedable = !pet->plant()->publicly_breedable;
    h.pets.store.changed(*pet);
    return true;
}

// [int32 state][int32 plant][int32 plant]: Arcturus's BreedMonsterplantsEvent, state 0 (MonsterplantPet.breed): two plants that may
// both be bred no longer may, and each owner in the room gets a seed (a rare one, by chance, of two rare plants).
bool on_breed_plants(Hotel& h, Connection& c, Reader& r) {
    const int32_t state = r.i32();
    if (!r.ok()) return false;
    if (state != 0) return true;
    const int32_t one_id = r.i32(), two_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me || one_id == two_id) return true;
    const auto [one, one_unit] = pet_in_room(h, *room, one_id);
    const auto [two, two_unit] = pet_in_room(h, *room, two_id);
    if (!one || !two || !one->plant() || !two->plant() || !one->plant()->can_breed || !two->plant()->can_breed) return true;
    const int64_t t = pet_now_s();
    for (Pet* p : {one, two}) {
        p->plant()->can_breed = false;
        p->plant()->publicly_breedable = false;
        h.pets.store.changed(*p);
    }
    send_room(*room, PetStatusUpdateComposer{two_unit->id, *two, t});
    send_room(*room, PetStatusUpdateComposer{one_unit->id, *one, t});
    set_pet_status(*one_unit, "gst", "reb");
    set_pet_status(*two_unit, "gst", "reb");
    send_unit_status(*room, *one_unit);
    send_unit_status(*room, *two_unit);
    remove_pet_status(*one_unit, "gst");
    remove_pet_status(*two_unit, "gst");
    const int32_t a = one->plant()->rarity(), b = two->plant()->rarity();
    // (Arcturus's monsterplant.seed.item_id settings name no item; the seeds here are the ones by name.)
    const bool rare = !(a < 8 || b < 8 || random_below(100) > a + b);
    User* owners[] = {owner_in(h, *room, *one), one->owner_id != two->owner_id ? owner_in(h, *room, *two) : nullptr};
    for (User* owner : owners) {
        if (!owner) continue;
        progress_achievement_named(h, *owner, "MonsterPlantBreeder", 5);
        definition_named(h, *owner, rare ? "mnstr_seed_rare" : "mnstr_seed", [](Hotel&, User& u, const items::Definition& seed) {
            if (const inventory::Item* item = u.inventory.items.add(seed->id())) {
                const int32_t id = item->id;
                notify_new_items(u, std::span<const int32_t>{&id, 1});
            }
        });
    }
    return true;
}

// [int32 pet]: Arcturus's CompostMonsterplantEvent, by the plant's owner, once it is dead: a compost heap where it stood, and the plant
// gone for good.
bool on_compost_plant(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    if (!pet || pet->owner_id != c.user->id || !pet->plant() || !pet->plant()->dead(pet_now_s())) return true;
    definition_named(h, *c.user, "mnstr_compost", [pet_id](Hotel& h, User& u, const items::Definition& compost) {
        Room* room = u.room;
        const auto [pet, unit] = room ? pet_in_room(h, *room, pet_id) : PetInRoom{};
        if (!pet) return;
        if (const int32_t id = inventory::ItemsComponent::take_id())
            put_on_floor(h, *room,
                         RoomItem{.id = id, .owner_id = pet->owner_id, .definition_id = compost->id(), .definition = compost,
                                  .x = unit->x, .y = unit->y, .z = unit->z, .rotation = unit->body_rotation, .wall_position = {},
                                  .extradata = "0", .limited_number = 0, .limited_stack = 0, .ticks = 0},
                         u.username());
        send_room(*room, RoomUserRemoveComposer{unit->id});
        std::erase_if(room->units, [pet_id](const RoomUnit& x) { return !x.is_user() && x.pet_id == pet_id; });
        h.pets.store.remove(pet_id);
    });
    return true;
}

}  // namespace hotel
