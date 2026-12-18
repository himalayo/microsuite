// Horses (Arcturus's HorsePet and RideablePet): riding them, who may, their saddle, and the products that dye their coat and mane.
// A rider's unit is the horse's: it walks, a unit higher, and the horse goes with it (follow_riders).
#include <charconv>
#include <cmath>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include "hotel/hotel.hpp"
#include "hotel/items/definitions.hpp"
#include "hotel/pets/pets.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/users/furniture.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

constexpr int32_t RIDING_EFFECT = 77;
constexpr int64_t RIDE_WAIT_S = 3;  // the horse stands still for its rider-to-be (Arcturus's setWalkTimeOut(3 + now))

void stop(RoomUnit& u) {
    u.path.clear();
    u.wanted.reset();
    u.goal_x = u.x;
    u.goal_y = u.y;
}

// The number after the name's second '_' (Java's Integer.parseInt(name.split("_")[2])); false when there is none.
bool product_number(std::string_view name, int32_t& n) {
    const size_t a = name.find('_');
    const size_t b = a == std::string_view::npos ? a : name.find('_', a + 1);
    if (b == std::string_view::npos) return false;
    const std::string_view digits = name.substr(b + 1, name.find('_', b + 1) - b - 1);
    const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), n);
    return ec == std::errc{} && end == digits.data() + digits.size();
}

}  // namespace

RoomUnit* rider_of(Room& room, int32_t pet_id) {
    for (RoomUnit& u : room.units)
        if (u.is_user() && u.riding_pet == pet_id) return &u;
    return nullptr;
}

void mount(Hotel&, Room& room, RoomUnit& rider, Pet& horse, RoomUnit& horse_unit) {
    stop(rider);
    rider.moving = false;
    rider.sitting = false;
    rider.furni_sit.reset();
    rider.furni_lay.reset();
    give_effect(room, rider, RIDING_EFFECT, EFFECT_FOR_EVER, pet_now_s());
    rider.riding_pet = horse.id;
    rider.wanted.reset();
    rider.x = rider.prev_x = rider.goal_x = horse_unit.x;
    rider.y = rider.prev_y = rider.goal_y = horse_unit.y;
    rider.z = rider.prev_z = horse_unit.z + 1;
    rider.head_rotation = rider.body_rotation = horse_unit.body_rotation;
    rider.status_changed = true;  // and again on the next tick (statusUpdate(true))
    send_unit_status(room, rider);
    send_room(room, RoomUserEffectComposer{rider.id, rider.effect});
    horse.life.task = PetTask::Ridden;
}

void dismount(Hotel& h, Room& room, RoomUnit& rider, bool removing) {
    const int32_t pet_id = std::exchange(rider.riding_pet, 0);
    if (pet_id == 0) return;
    const RoomUnit* horse_unit = room.pet_unit(pet_id);
    if (Pet* horse = h.pets.store.find(pet_id)) horse->life.task = PetTask::Free;
    give_effect(room, rider, 0, EFFECT_FOR_EVER, pet_now_s());
    if (horse_unit) rider.z = rider.prev_z = horse_unit->z;
    stop(rider);
    rider.moving = false;
    send_unit_status(room, rider);
    if (!removing)
        for (int32_t rotation = 0; rotation < 8; rotation++)
            if (const auto [x, y] = tile_in_front(rider.x, rider.y, rotation); open_tile(room, x, y)) {
                walk_to(room, rider, x, y);
                break;
            }
    rider.status_changed = true;
}

void follow_riders(Hotel& h, Room& room, std::vector<uint16_t>& updated) {
    const auto mark = [&updated](size_t i) {
        if (std::ranges::find(updated, uint16_t(i)) == updated.end()) updated.push_back(uint16_t(i));
    };
    for (size_t i = 0; i < room.units.size(); i++) {
        RoomUnit& unit = room.units[i];
        if (unit.is_user()) {
            if (unit.riding_pet && !room.pet_unit(unit.riding_pet)) unit.riding_pet = 0;  // its horse is gone
            continue;
        }
        Pet* pet = h.pets.store.find(unit.pet_id);
        if (!pet || pet->life.task != PetTask::Ridden) continue;
        const RoomUnit* rider = rider_of(room, pet->id);
        if (!rider) {  // the rider left the room (Arcturus's RoomManager.leaveRoom)
            pet->life.task = PetTask::Free;
            stop(unit);
            continue;
        }
        const bool stepped = std::ranges::find(updated, uint16_t(rider - room.units.data())) != updated.end();
        unit.x = rider->x;
        unit.y = rider->y;
        unit.z = rider->z - 1;
        unit.prev_x = rider->prev_x;
        unit.prev_y = rider->prev_y;
        unit.prev_z = rider->prev_z - 1;
        unit.head_rotation = unit.body_rotation = rider->body_rotation;
        unit.moving = rider->moving;
        unit.path.clear();
        unit.goal_x = unit.x;
        unit.goal_y = unit.y;
        if (stepped) mark(i);
    }
}

bool use_on_horse(Hotel& h, Room& room, RoomItem& item, Pet& pet, RoomUnit& unit) {
    Horse& horse = *pet.horse();
    std::string name = item.definition->name();
    for (char& ch : name) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    int32_t n = 0;
    if (name.starts_with("horse_dye")) {
        if (!product_number(name, n)) return false;
        pet.race = n == 0 ? 0 : n >= 13 && n <= 17 ? (2 + n) * 4 + 1 : n * 4 - 2;
    } else if (name.starts_with("horse_hairdye")) {
        if (!product_number(name, n)) return false;
        horse.hair_color = n == 0 ? -1 : n == 1 ? 1 : n >= 13 && n <= 17 ? 68 + n : 48 + n;
    } else if (name.starts_with("horse_hairstyle")) {
        if (!product_number(name, n)) return false;
        horse.hair_style = n == 0 ? -1 : 100 + n;
    } else if (name.starts_with("horse_saddle")) {
        if (horse.saddle) return false;  // Arcturus puts the new one on, and the one it had is gone
        horse.saddle = true;
        horse.saddle_definition = item.definition_id;
    } else {
        return false;
    }
    h.pets.store.changed(pet);
    send_room(room, HorseFigureComposer{unit.id, pet});
    const RoomItem gone = take_item(h, room, item.id);
    send_room(room, FloorItemRemovedComposer{gone, true});
    return true;
}

// [int32 pet]: Arcturus's PetRideSettingsEvent, by the horse's owner: whether anyone may ride it. Someone else on it when nobody may
// gets off. Its owner is shown its look again.
bool on_pet_ride_settings(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    if (!pet || pet->owner_id != c.user->id || !pet->horse()) return true;
    Horse& horse = *pet->horse();
    horse.anyone_can_ride = !horse.anyone_can_ride;
    h.pets.store.changed(*pet);
    if (RoomUnit* rider = rider_of(*room, pet->id); rider && !horse.anyone_can_ride && rider != me) dismount(h, *room, *rider);
    send(c, HorseFigureComposer{unit->id, *pet});
    return true;
}

// [int32 pet]: Arcturus's HorseRideEvent. Who rides gets off; who does not walks up to the horse, if nobody is on it and they may
// ride it, and gets on once next to it, the horse standing still meanwhile.
bool on_pet_ride(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me || !room->model_data) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    if (!pet || !pet->horse()) return true;
    if (me->riding_pet) return dismount(h, *room, *me), true;
    if (rider_of(*room, pet->id)) return true;
    if (!pet->horse()->anyone_can_ride && c.user->id != pet->owner_id) return true;
    for (int32_t rotation = 0; rotation < 8; rotation++) {
        const auto [x, y] = tile_in_front(unit->x, unit->y, rotation);
        if (!open_tile(*room, x, y)) continue;
        walk_to(*room, *me, x, y);
        pet->life.walk_after_s = pet_now_s() + RIDE_WAIT_S;
        stop(*unit);
        if (std::hypot(double(me->x - unit->x), double(me->y - unit->y)) <= 1)
            return mount(h, *room, *me, *pet, *unit), true;
        std::erase_if(h.pets.walks_up, [&c](const PetWalkUp& w) { return w.user_id == c.user->id; });
        h.pets.walks_up.push_back({PetWalkUp::To::Ride, room->id, c.user->id, pet->id, x, y});
        return true;
    }
    return true;
}

// [int32 pet]: Arcturus's HorseRemoveSaddleEvent, by the horse's owner: the saddle comes off, into their inventory. (A horse saved
// with no saddle's furniture gets the first saddle back, as Arcturus gives.)
bool on_remove_saddle(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    if (!pet || pet->owner_id != c.user->id || !pet->horse() || !pet->horse()->saddle) return true;
    const auto take_off = [pet_id](Hotel& h, User& u, const items::Definition& saddle) {
        Room* room = u.room;
        const auto [pet, unit] = room ? pet_in_room(h, *room, pet_id) : PetInRoom{};
        if (!pet || !pet->horse() || !pet->horse()->saddle) return;
        if (u.inventory.items.full()) return;  // it stays on, rather than coming off into nowhere
        pet->horse()->saddle = false;
        h.pets.store.changed(*pet);
        send_room(*room, HorseFigureComposer{unit->id, *pet});
        if (const inventory::Item* item = u.inventory.items.add(saddle->id())) {
            const int32_t id = item->id;
            notify_new_items(u, std::span<const int32_t>{&id, 1});
        }
    };
    const int32_t saddle = pet->horse()->saddle_definition;
    if (saddle == 0) return definition_named(h, *c.user, "horse_saddle1", take_off), true;
    h.item_definitions.fetch({saddle}, [&h, user_id = c.user->id, take_off](bool, std::vector<items::Definition>& defs) {
        if (User* u = h.users.find_by_id(user_id); u && !defs.empty() && defs[0]) take_off(h, *u, defs[0]);
    });
    return true;
}

}  // namespace hotel
