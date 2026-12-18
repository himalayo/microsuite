// Pets in rooms: their units, and their life there (Arcturus's Room.loadPets, addPet, Pet.cycle and what it calls).
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>

#include "core/clock.hpp"
#include "hotel/common/random.hpp"
#include "hotel/hotel.hpp"
#include "hotel/pets/pets.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

void set_pet_status(RoomUnit& u, std::string_view key, std::string value) {
    for (auto& s : u.statuses)
        if (s.first == key) {
            s.second = std::move(value);
            return;
        }
    u.statuses.emplace_back(std::string(key), std::move(value));
}

bool remove_pet_status(RoomUnit& u, std::string_view key) {
    return std::erase_if(u.statuses, [key](const auto& s) { return s.first == key; }) > 0;
}

namespace {

// The statuses a pet's action may be (Arcturus's RoomUnitStatus keys); an action that is none of them is not taken.
constexpr std::string_view STATUSES[] = {
    "mv", "sit-in", "sit", "sit-out", "lay-in", "lay", "lay-out", "flatctrl", "sign", "gst", "wav", "trd", "dip", "eat-in", "eat",
    "eat-out", "beg", "ded-in", "ded", "ded-out", "jmp-in", "jmp", "jmp-out", "pla-in", "pla", "pla-out", "spk", "crk", "rlx",
    "wng", "flm", "rip", "grw", "grw1", "grw2", "grw3", "grw4", "grw5", "grw6", "grw7", "kck", "wag", "dan", "ams", "swm", "trn",
    "srp", "srp-in", "slp-in", "slp", "slp-out",
};

// Arcturus's randomHappyAction, randomSadAction and randomAction: one of the type's actions, as a status.
void random_action(RoomUnit& u, const std::vector<std::string>& actions) {
    if (actions.empty()) return;
    const std::string& a = actions[size_t(random_below(int32_t(actions.size())))];
    for (const std::string_view key : STATUSES)
        if (a.size() == key.size() && std::ranges::equal(a, key, [](char x, char y) { return std::tolower(x) == y; }))
            return set_pet_status(u, key, "");
}

// Arcturus's Pet.say, with one of the type's vocals of the kind: the room hears it as the pet's talk, with no gesture (a pet's
// RoomChatMessage looks for no faces in it, as a user's does).
void say(Room& room, const RoomUnit& unit, const PetType& type, PetVocal kind) {
    const std::vector<std::string>& vocals = type.vocals[size_t(kind)];
    if (vocals.empty()) return;
    const std::string& message = vocals[size_t(random_below(int32_t(vocals.size())))];
    const RoomChatComposer chat{packets::out::ROOM_USER_TALK, unit.id, message, 0, 0};
    SharedPacket line{chat};
    for (RoomUnit& other : room.users())  // Room.petChat: not to those who ignore pets
        if (Connection* c = connection_of(*other.user); c && !other.user->settings.ignore_pets) line.send(*c);
}

bool walking(const RoomUnit& u) { return u.x != u.goal_x || u.y != u.goal_y; }  // Arcturus's isWalking

// A monster plant never walks, nor a horse with someone on it.
bool can_walk(const Pet& p) { return p.life.task != PetTask::Down && p.life.task != PetTask::Ridden && !p.plant(); }

// Arcturus's getRandomWalkableTile, tried ten times: a tile that is neither blocked nor off the model, walked to.
void walk_somewhere(Room& room, RoomUnit& unit) {
    const RoomModel& m = *room.model_data;
    for (int i = 0; i < 10; i++) {
        const int32_t x = random_below(m.width()), y = random_below(m.height());
        const TileState s = tile_state(room, x, y);
        if (s != TileState::Blocked && s != TileState::Invalid) return walk_to(room, unit, x, y);
    }
}

// Arcturus's findNest, with no nests: it lies down where it is, and sleeps.
void lie_down(Room& room, RoomUnit& unit, Pet& pet) {
    set_pet_status(unit, "lay", height_string(stack_height(room, unit.x, unit.y)));
    say(room, unit, *pet.life.type, PetVocal::Sleeping);
    pet.life.task = PetTask::Down;
}

// Arcturus's clearPosture: what it is doing goes, but its moving, sitting, lying, gesture and death. True when it keeps any.
bool clear_posture(RoomUnit& unit) {
    std::erase_if(unit.statuses, [](const auto& s) {
        return s.first != "sit" && s.first != "lay" && s.first != "gst" && s.first != "rip";
    });
    return unit.moving || !unit.statuses.empty();
}

// Arcturus's updateGesture.
void update_gesture(Room& room, RoomUnit& unit, Pet& pet, int64_t t) {
    PetLife& l = pet.life;
    l.gesture_at_s = t;
    if (pet.energy < 30) {
        set_pet_status(unit, "gst", "trd");
        lie_down(room, unit, pet);
    } else if (pet.happiness == PET_MAX_HAPPINESS) {
        set_pet_status(unit, "gst", "lov");
    } else if (pet.happiness >= 90) {
        random_action(unit, l.type->happy_actions);
        set_pet_status(unit, "gst", "sml");
    } else if (pet.happiness <= 5) {
        random_action(unit, l.type->sad_actions);
        set_pet_status(unit, "gst", "sad");
    } else if (pet.hunger > 80) {
        set_pet_status(unit, "gst", "hng");  // with no food to go to
    } else if (pet.thirst > 80) {
        set_pet_status(unit, "gst", "thr");  // nor water
    } else if (l.idle_command_ticks > 240) {
        l.idle_command_ticks = 0;
        set_pet_status(unit, "gst", "que");
    }
}

// Arcturus's cycleRoomUnit, for a pet's own sitting and lying: they go when it stands still where no chair or bed is.
bool settle(Room& room, RoomUnit& unit) {
    if (walking(unit)) return false;
    bool changed = false;
    const RoomItem* chair = tallest_chair_at(room, unit.x, unit.y);
    if (!chair || !chair->definition->allow_sit()) changed |= remove_pet_status(unit, "sit");
    const RoomItem* top = top_item_at(room, unit.x, unit.y);
    if (!top || !top->definition->allow_lay()) changed |= remove_pet_status(unit, "lay");
    return changed;
}

}  // namespace

RoomUnit& add_pet_unit(Hotel& h, Room& room, Pet& pet) {
    RoomUnit unit;
    unit.id = room.next_unit_id++;
    unit.pet_id = pet.id;
    unit.x = unit.prev_x = unit.goal_x = pet.x;
    unit.y = unit.prev_y = unit.goal_y = pet.y;
    unit.z = unit.prev_z = pet.z;
    unit.head_rotation = unit.body_rotation = pet.rotation;
    room.units.push_back(unit);
    if (std::ranges::find(room.pet_owners_shown, pet.owner_id) == room.pet_owners_shown.end())
        room.pet_owners_shown.push_back(pet.owner_id);
    const int64_t t = pet_now_s();
    pet.life = {};
    pet.life.walk_after_s = pet.life.gesture_at_s = pet.life.posture_after_s = pet.life.random_action_at_s = pet.life.sad_at_s = t;
    pet.life.type = h.pets.types.find(pet.type);
    if (!pet.life.type)
        h.pets.types.fetch(pet.type, [&h, id = pet.id, type = pet.type](bool, PetTypeStore::Type t) {
            if (Pet* p = h.pets.store.find(id); p && p->room_id != 0 && p->type == type) p->life.type = std::move(t);
        });
    return room.units.back();
}

void return_pet(Hotel& h, Room& room, Pet& pet) {
    if (RoomUnit* rider = rider_of(room, pet.id)) dismount(h, room, *rider, true);
    if (const RoomUnit* unit = room.pet_unit(pet.id)) {
        send_room(room, RoomUserRemoveComposer{unit->id});
        pet.x = unit->x;
        pet.y = unit->y;
        pet.z = unit->z;
        pet.rotation = unit->body_rotation;
        room.units.erase_if([&pet](const RoomUnit& u) { return !u.is_user() && u.pet_id == pet.id; });
    }
    h.pets.store.set_room(pet, 0);
    pet.life = {};
    h.pets.store.changed(pet);
    if (User* owner = h.users.find_by_id(pet.owner_id); owner && owner->online()) send_to(*owner, PetAddedComposer{pet});
}

bool cycle_pet(Hotel& h, Room& room, RoomUnit& unit, Pet& pet) {
    PetLife& l = pet.life;
    bool update = pet.plant() && cycle_plant(h, room, unit, pet, pet_now_s());
    update |= settle(room, unit);
    if (!l.type || l.task == PetTask::Ridden) return update;  // not fetched yet; or its rider is what moves it
    const PetType& type = *l.type;
    l.idle_command_ticks++;
    const int64_t t = pet_now_s();
    if (t - l.gesture_at_s > 5 && remove_pet_status(unit, "gst")) update = true;
    if (t - l.posture_after_s > 1 && l.task == PetTask::Unset) {
        update |= clear_posture(unit);
        l.posture_after_s = t + 120;
    }
    if (!walking(unit)) {
        if (l.walk_after_s < t && can_walk(pet)) walk_somewhere(room, unit);
        if (l.task == PetTask::Down) {
            pet.hunger = std::max<int32_t>(pet.hunger - 1, 0);
            pet.thirst = std::max<int32_t>(pet.thirst - 1, 0);
            pet.add_energy(5);
            pet.add_happiness(1);
            if (pet.energy == pet.max_energy()) {  // awake
                remove_pet_status(unit, "lay");
                walk_somewhere(room, unit);
                l.task = PetTask::Unset;
                set_pet_status(unit, "gst", "nrg");
                l.gesture_at_s = t;
            }
        } else {
            pet.hunger = std::min<int32_t>(pet.hunger + 1, PET_MAX_NEED);
            pet.thirst = std::min<int32_t>(pet.thirst + 1, PET_MAX_NEED);
            if (pet.energy < pet.max_energy()) pet.energy++;
        }
    } else {
        l.walk_after_s = t + 20;  // Arcturus's random part of it is always less than its 20
        if (pet.energy >= 2) pet.add_energy(-1);
        pet.hunger = std::min<int32_t>(pet.hunger + 1, PET_MAX_NEED);
        pet.thirst = std::min<int32_t>(pet.thirst + 1, PET_MAX_NEED);
        if (pet.happiness > 0 && t - l.sad_at_s >= 30) {
            pet.happiness--;
            l.sad_at_s = t;
        }
    }
    if (t - l.gesture_at_s > 15) {
        update_gesture(room, unit, pet, t);
    } else if (t - l.random_action_at_s > 30) {
        random_action(unit, type.random_actions);
        l.random_action_at_s = t + 10 * random_below(60);
    }
    if (l.chat_after_s <= t) {
        if (pet.energy <= 30) {
            say(room, unit, type, PetVocal::Tired);
            if (pet.energy <= 10) lie_down(room, unit, pet);
        } else if (pet.happiness > 85) {
            say(room, unit, type, PetVocal::GenericHappy);
        } else if (pet.happiness < 15) {
            say(room, unit, type, PetVocal::GenericSad);
        } else if (pet.hunger > 50) {
            say(room, unit, type, PetVocal::Hungry);
        } else if (pet.thirst > 50) {
            say(room, unit, type, PetVocal::Thirsty);
        }
        const int32_t r = random_below(30);
        l.chat_after_s = t + (r < 3 ? 30 : r);
    }
    if (walking(unit) && unit.path.size() == 1 && remove_pet_status(unit, "gst")) update = true;
    return update;
}

namespace {

// Arcturus's addExperience: the room is told, and a pet past its level's end goes up one, as far as that end.
void add_experience(Hotel& h, Room& room, RoomUnit& unit, Pet& pet, int32_t amount) {
    const int32_t level = pet.level();
    pet.experience += amount;
    send_room(room, PetExperienceComposer{pet.id, unit.id, amount});
    if (level >= int32_t(std::size(PET_EXPERIENCES)) + 1 || pet.experience < PET_EXPERIENCES[level - 1]) return;
    pet.experience = PET_EXPERIENCES[level - 1];  // Arcturus's levelUp
    if (pet.life.type) say(room, unit, *pet.life.type, PetVocal::LevelUp);
    pet.add_happiness(100);
    set_pet_status(unit, "gst", "exp");
    pet.life.gesture_at_s = pet_now_s();
    if (User* owner = h.users.find_by_id(pet.owner_id); owner && owner->online())
        progress_achievement_named(h, *owner, "PetLevelUp", 1);
    send_room(room, PetLevelUpdateComposer{unit.id, pet.id, pet.level()});
}

}  // namespace

// Arcturus's Pet.scratched, by the user.
void respect_pet(Hotel& h, Room& room, User& u, Pet& pet) {
    RoomUnit* unit = room.pet_unit(pet.id);
    if (!unit) return;
    pet.add_happiness(10);
    add_experience(h, room, *unit, pet, 10);
    pet.respect++;
    h.pets.store.changed(pet);
    u.set_pet_respect_points_to_give(u.pet_respect_points_to_give() - 1);
    send_room(room, PetRespectedComposer{pet});
    progress_achievement_named(h, u, "PetRespectGiver", 1);
    if (User* owner = h.users.find_by_id(pet.owner_id); owner && owner->online())
        progress_achievement_named(h, *owner, "PetRespectReceiver", 1);
}

namespace {

// Those walking up to a pet in the room, once the tick's statuses are out. To respect it, they do once there, stopped or gone
// elsewhere (RoomUnitWalkToLocation's success and failure, which do the same); to ride it, once next to it, the horse standing
// still for them until then, and not once they walk elsewhere (RoomUnitRidePet). Who left the room, or whose pet did, do neither.
void walks_up(Hotel& h, Room& room) {
    std::vector<PetWalkUp> done;
    std::erase_if(h.pets.walks_up, [&](const PetWalkUp& w) {
        if (w.room_id != room.id) return false;
        User* u = h.users.find_by_id(w.user_id);
        const RoomUnit* unit = u && u->room == &room ? room.unit_of(*u) : nullptr;
        RoomUnit* pet_unit = room.pet_unit(w.pet_id);
        if (!unit || !pet_unit) return true;
        const bool elsewhere = unit->goal_x != w.x || unit->goal_y != w.y;
        if (w.to == PetWalkUp::To::Ride) {
            if (elsewhere || unit->riding_pet) return true;
            if (std::hypot(double(unit->x - pet_unit->x), double(unit->y - pet_unit->y)) > 1) {
                if (Pet* pet = h.pets.store.find(w.pet_id)) pet->life.walk_after_s = pet_now_s() + 3;
                pet_unit->path.clear();
                pet_unit->goal_x = pet_unit->x;
                pet_unit->goal_y = pet_unit->y;
                return false;
            }
            done.push_back(w);
            return true;
        }
        const bool there = unit->x == w.x && unit->y == w.y;
        const bool over = there || elsewhere || (unit->path.empty() && !unit->moving);
        if (over) done.push_back(w);
        return over;
    });
    for (const PetWalkUp& w : done) {
        User* u = h.users.find_by_id(w.user_id);
        Pet* pet = h.pets.store.find(w.pet_id);
        if (!u || !pet || pet->room_id != room.id) continue;
        if (w.to == PetWalkUp::To::Respect) {
            respect_pet(h, room, *u, *pet);
        } else if (RoomUnit* me = room.unit_of(*u); me && !rider_of(room, pet->id)) {
            if (RoomUnit* horse = room.pet_unit(pet->id)) mount(h, room, *me, *pet, *horse);
        }
    }
}

// The pets the room loads with: units of their own, numbered first (Arcturus's loadPets, by id).
void load_pets(Hotel& h, const RoomStarted& e) {
    for (Pet* pet : h.pets.store.in_room(e.room.id)) add_pet_unit(h, e.room, *pet);
}

// Who comes in is shown the pets, each with its status (Arcturus's RoomManager, after the floor items). A pet the room loaded off
// its model (a model changed since) stands at the door.
void show_pets(Hotel& h, const OtherUnitsShowing& e) {
    Room& room = e.room;
    std::vector<ShownPet> shown;
    for (RoomUnit& unit : room.units) {
        if (unit.is_user()) continue;
        const Pet* pet = h.pets.store.find(unit.pet_id);
        if (!pet) continue;
        if (room.model_data && !is_tile(*room.model_data, unit.x, unit.y)) {
            const RoomModel& m = *room.model_data;
            unit.x = unit.prev_x = unit.goal_x = m.door_x();
            unit.y = unit.prev_y = unit.goal_y = m.door_y();
            unit.z = unit.prev_z = height_at(m, unit.x, unit.y);
            unit.head_rotation = unit.body_rotation = m.door_direction();
        }
        const User* owner = h.users.find_by_id(pet->owner_id);
        shown.push_back({*pet, unit, owner ? owner->username() : std::string_view{}});
    }
    if (shown.empty()) return;
    send_to(e.user, RoomPetsComposer{shown, pet_now_s()});
    for (const ShownPet& s : shown) send_to(e.user, RoomUserStatusComposer{std::span<const RoomUnit>{&s.unit, 1}});
}

// The pets' part of the room's tick, in the order of its units.
void cycle_pets(Hotel& h, const UnitsStepped& e) {
    follow_riders(h, e.room, e.updated);
    for (size_t i = 0; i < e.room.units.size(); i++) {
        RoomUnit& unit = e.room.units[i];
        if (unit.is_user()) continue;
        Pet* pet = h.pets.store.find(unit.pet_id);
        if (pet && cycle_pet(h, e.room, unit, *pet) && std::ranges::find(e.updated, uint16_t(i)) == e.updated.end())
            e.updated.push_back(uint16_t(i));
    }
}

// The room unloaded: its pets stay in it, where they stand, until it is loaded again.
void put_pets_away(Hotel& h, const RoomDisposed& e) {
    for (const RoomUnit& unit : e.room.units) {
        if (unit.is_user()) continue;
        if (Pet* pet = h.pets.store.find(unit.pet_id)) {
            pet->x = unit.x;
            pet->y = unit.y;
            pet->z = unit.z;
            pet->rotation = unit.body_rotation;
            pet->life = {};
            h.pets.store.changed(*pet);
        }
    }
    std::erase_if(h.pets.walks_up, [&e](const PetWalkUp& w) { return w.room_id == e.room.id; });
}

// A removed room's pets back to their owners (Arcturus's RequestDeleteRoomEvent).
void room_removed(Hotel& h, const RoomChanged& e) {
    if (h.rooms.find(e.room_id)) return;
    for (Pet* pet : h.pets.store.in_room(e.room_id)) {
        h.pets.store.set_room(*pet, 0);
        pet->life = {};
        h.pets.store.changed(*pet);
        if (User* owner = h.users.find_by_id(pet->owner_id); owner && owner->online()) send_to(*owner, PetAddedComposer{*pet});
    }
    std::erase_if(h.pets.walks_up, [&e](const PetWalkUp& w) { return w.room_id == e.room_id; });
}

}  // namespace

void listen_pets(Hotel& h) {
    h.rooms.events.listen<RoomStarted>(load_pets);
    h.rooms.events.listen<OtherUnitsShowing>(show_pets);
    h.rooms.events.listen<StepsShown>([](Hotel& h, const StepsShown& e) { walks_up(h, e.room); });
    h.rooms.events.listen<UnitsStepped>(cycle_pets);
    h.rooms.events.listen<RoomDisposed>(put_pets_away);
    h.events.listen<RoomChanged>(room_removed);
}

}  // namespace hotel
