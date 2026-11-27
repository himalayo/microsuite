// Pets, as Arcturus's pet handlers and Pet.cycle as Nitro sees them: one's pets in one's inventory, placing them in a room, moving
// and picking them up, their information and what they can be taught, respecting (scratching) them, and the catalog's palettes of
// a pet type and its check of a pet's name. In a room a pet is a unit like a user's (hotel/rooms/rooms.hpp), loaded with the room
// before any user, shown after the furniture, and living its life on each of the room's ticks: walking about, saying things, its
// gestures, getting tired, hungry and thirsty, and sleeping it off.
//
// Horses are ridden and dressed (horses.cpp), monster plants grow, die, are bred and composted (plants.cpp), pet packages open into
// pets and breeding nests are confirmed and called off (packages.cpp).
//
// Not kept yet: buying pets, food, drinks, toys, nests a pet walks into and the offspring bred there, and the commands pets are
// given in the chat.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

#include "hotel/pets/composers.hpp"
#include "hotel/pets/pet.hpp"
#include "hotel/pets/types.hpp"

namespace hotel {

struct Hotel;
struct Connection;
struct Room;
struct RoomUnit;
struct User;
class Reader;
class Router;
struct RoomItem;
namespace items {
class ItemDefinition;
}

inline constexpr int32_t MAX_PETS_IN_ROOM = 10;       // hotel.pets.max.room
inline constexpr size_t MAX_PETS_IN_INVENTORY = 25;   // Arcturus's PetManager.MAXIMUM_PET_INVENTORY_SIZE
inline constexpr int32_t PET_NAME_MIN = 3, PET_NAME_MAX = 15;  // hotel.pets.name.length.min and max

bool on_pets_inventory(Hotel& h, Connection& c, Reader& r);
bool on_place_pet(Hotel& h, Connection& c, Reader& r);
bool on_pickup_pet(Hotel& h, Connection& c, Reader& r);
bool on_move_pet(Hotel& h, Connection& c, Reader& r);
bool on_pet_info(Hotel& h, Connection& c, Reader& r);
bool on_pet_training_panel(Hotel& h, Connection& c, Reader& r);
bool on_respect_pet(Hotel& h, Connection& c, Reader& r);
bool on_pet_palettes(Hotel& h, Connection& c, Reader& r);
bool on_check_pet_name(Hotel& h, Connection& c, Reader& r);
bool on_use_pet_product(Hotel& h, Connection& c, Reader& r);
// horses.cpp
bool on_pet_ride_settings(Hotel& h, Connection& c, Reader& r);
bool on_pet_ride(Hotel& h, Connection& c, Reader& r);
bool on_remove_saddle(Hotel& h, Connection& c, Reader& r);
// plants.cpp
bool on_toggle_plant_breeding(Hotel& h, Connection& c, Reader& r);
bool on_breed_plants(Hotel& h, Connection& c, Reader& r);
bool on_compost_plant(Hotel& h, Connection& c, Reader& r);
// packages.cpp
bool on_open_pet_package(Hotel& h, Connection& c, Reader& r);
bool on_confirm_pet_breeding(Hotel& h, Connection& c, Reader& r);
bool on_cancel_pet_breeding(Hotel& h, Connection& c, Reader& r);

// The pet's unit in the room (a new one, numbered next, at the pet's place), as when the room loads it or it is placed; its life
// starts, and its type is fetched for it.
RoomUnit& add_pet_unit(Hotel& h, Room& room, Pet& pet);
// The pet's unit out of its room, everyone there told, and the pet into its owner's inventory, the owner told when online.
void return_pet(Hotel& h, Room& room, Pet& pet);
// The pet's part of a room tick (Arcturus's Pet.cycle), after the units' steps. True when its status changed.
bool cycle_pet(Hotel& h, Room& room, RoomUnit& unit, Pet& pet);
// Arcturus's Pet.scratched, by the user: happier, wiser, respected; the user has a respect less to give.
void respect_pet(Hotel& h, Room& room, User& u, Pet& pet);

// ---- horses.cpp ----
// The user's unit gets on the horse (Arcturus's RoomUnitRidePet, once next to it).
void mount(Hotel& h, Room& room, RoomUnit& rider, Pet& horse, RoomUnit& horse_unit);
// The unit gets off its horse (Arcturus's dismountPet), and steps off it unless the horse is being taken away.
void dismount(Hotel& h, Room& room, RoomUnit& rider, bool removing = false);
// Who rides the pet in the room, or nullptr.
RoomUnit* rider_of(Room& room, int32_t pet_id);
// After the units' steps: horses go where their riders went, and those whose rider left are free again. updated as UnitsStepped's.
void follow_riders(Hotel& h, Room& room, std::vector<uint16_t>& updated);
// The product used on a horse (Arcturus's PetUseItemEvent, for a HorsePet): true when it was, and the item is gone.
bool use_on_horse(Hotel& h, Room& room, RoomItem& item, Pet& pet, RoomUnit& unit);

// ---- plants.cpp ----
// A monster plant's part of a room tick, before a pet's (MonsterplantPet.cycle): it grows or dies. True when its status changed.
bool cycle_plant(Hotel& h, Room& room, RoomUnit& unit, Pet& pet, int64_t now_s);
bool use_on_plant(Hotel& h, Room& room, User& u, RoomItem& item, Pet& pet, RoomUnit& unit);

// ---- used across hotel/pets ----
int64_t pet_now_s();
// The tile in front of (x, y), turned rotation (Arcturus's getTileInFront).
std::pair<int32_t, int32_t> tile_in_front(int32_t x, int32_t y, int32_t rotation);
// Arcturus's RoomTile.isWalkable with an OPEN state: an open tile on the model, whoever stands on it.
bool open_tile(const Room& room, int32_t x, int32_t y);
// The pet in the room, with its unit; both null when it is not there.
struct PetInRoom {
    Pet* pet = nullptr;
    RoomUnit* unit = nullptr;
};
PetInRoom pet_in_room(Hotel& h, Room& room, int32_t pet_id);
std::string_view pet_owner_name(const Hotel& h, const Pet& pet);
// A pet's statuses (RoomUnit::statuses), set, removed and asked for.
void set_pet_status(RoomUnit& u, std::string_view key, std::string value);
bool remove_pet_status(RoomUnit& u, std::string_view key);
// The room is told the unit's status at once (a RoomUserStatus of it alone).
void send_unit_status(Room& room, const RoomUnit& unit);
// The furniture definition of the name (furni:by_name), for the user: done runs on the game thread with it, when there is one.
void definition_named(Hotel& h, User& u, std::string name,
                      std::function<void(Hotel&, User&, const std::shared_ptr<const items::ItemDefinition>&)> done);
// A pet made into the room where it says, shown to everyone there (Arcturus's placePet); off the model, at the door.
RoomUnit& place_pet(Hotel& h, Room& room, Pet& pet, int32_t x, int32_t y, double z, int32_t rotation);

// Pets follow their rooms: loaded with one, shown to who enters, living on its ticks, put away when it is unloaded and returned to
// their owners when it is removed; someone walking to a pet to respect it does once there.
void listen_pets(Hotel& h);
void route_pets(Router& router);

}  // namespace hotel
