// Furniture that makes pets: a pet package (a gnome's box, an egg...) its owner names, which opens into the pet where it stood
// (Arcturus's PetPackageNameEvent), and a breeding nest's confirming and calling off (InteractionPetBreedingNest).
#include <string>
#include <string_view>

#include "hotel/catalog/composers.hpp"
#include "hotel/common/random.hpp"
#include "hotel/hotel.hpp"
#include "hotel/items/definitions.hpp"
#include "hotel/pets/pets.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

// What each package opens into (PetPackageNameEvent): a plain pet of a type, or a gnome or a leprechaun.
struct Package {
    std::string_view item;
    int32_t type;
};
constexpr Package PACKAGES[] = {{"val11_present", 11},    {"gnome_box", GNOME_TYPE},   {"leprechaun_box", LEPRECHAUN_TYPE},
                                {"velociraptor_egg", 34}, {"pterosaur_egg", 33}, {"petbox_epic", 32}};

// Java's name.matches("^[a-zA-Z0-9]*$").
bool package_name(std::string_view s) {
    for (const char ch : s)
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))) return false;
    return true;
}

// Arcturus's randomGnomeColor: any of 34 but 19 and 27, the leprechaun's.
int32_t gnome_colour() {
    int32_t c = 19;
    while (c == 19 || c == 27) c = random_below(34);
    return c;
}

// Arcturus's createGnome's look, and createLeprechaun's.
std::string gnome_look(int32_t type) {
    if (type == LEPRECHAUN_TYPE) return "5 0 -1 0 1 102 19 2 201 27 3 302 23 4 401 27";
    constexpr int32_t SKINS[] = {0, 1, 6, 7};
    const auto n = [](int32_t v) { return std::to_string(v); };
    std::string look = "5 0 -1 " + n(SKINS[random_below(4)]) + " 1 10" + n(1 + random_below(2)) + " " + n(gnome_colour());
    look += " 2 201 " + n(gnome_colour());
    look += " 3 30" + n(1 + random_below(2)) + " " + n(gnome_colour());
    return look + " 4 40" + n(random_below(2)) + " " + n(gnome_colour());
}

// The package opens into the pet (nullptr: none could be made): it stands where the package stood, which goes. The widget closes.
void open_package(Hotel& h, User& u, Room& room, int32_t item_id, Pet* pet) {
    RoomItem* item = find_item(room, item_id);
    if (pet && item) {
        place_pet(h, room, *pet, item->x, item->y, item->z, item->rotation);
        const RoomItem gone = take_item(h, room, item_id);
        send_room(room, FloorItemRemovedComposer{gone});
        if (room.model_data && is_tile(*room.model_data, gone.x, gone.y)) update_tiles(room, Tiles{{gone.x, gone.y}});
    } else {
        if (pet) h.pets.store.remove(pet->id);
        send_to(u, AlertPurchaseFailedComposer{AlertPurchaseFailedComposer::SERVER_ERROR});
    }
    send_to(u, PetPackageResultComposer{item_id, PetPackageResultComposer::CLOSE_WIDGET, ""});
}

// A breeding nest of the user's room, by id.
RoomItem* nest(Connection& c, int32_t item_id) {
    const auto [room, me] = in_room(c);
    RoomItem* item = me ? find_item(*room, item_id) : nullptr;
    return item && item->definition && item->definition->interaction() == "breeding_nest" ? item : nullptr;
}

}  // namespace

RoomUnit& place_pet(Hotel& h, Room& room, Pet& pet, int32_t x, int32_t y, double z, int32_t rotation) {
    if (!room.model_data || !is_tile(*room.model_data, x, y)) {
        x = room.model_data ? room.model_data->door_x() : 0;
        y = room.model_data ? room.model_data->door_y() : 0;
    }
    h.pets.store.set_room(pet, room.id);
    pet.x = x;
    pet.y = y;
    pet.z = z;
    pet.rotation = rotation;
    h.pets.store.changed(pet);
    RoomUnit& unit = add_pet_unit(h, room, pet);
    send_room(room, RoomPetsComposer{{{pet, unit, pet_owner_name(h, pet)}}, pet_now_s()});
    return unit;
}

// [int32 item][str name]: Arcturus's PetPackageNameEvent, by the package's owner. A name of anything but letters and digits is
// refused, with the name; a good one opens the package, into a pet of that name (of a random race of its type).
bool on_open_pet_package(Hotel& h, Connection& c, Reader& r) {
    const int32_t item_id = r.i32();
    const std::string name(r.str());
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    RoomItem* item = me ? find_item(*room, item_id) : nullptr;
    User& u = *c.user;
    if (item && item->definition && item->owner_id == u.id) {
        if (!package_name(name)) return send(c, PetPackageResultComposer{item_id, PetPackageResultComposer::INVALID_CHARS, name}), true;
        const Package* package = nullptr;
        for (const Package& p : PACKAGES)
            if (item->definition->name() == p.item) package = &p;
        if (!package) return open_package(h, u, *room, item_id, nullptr), true;
        const int32_t type = package->type;
        if (type == GNOME_TYPE || type == LEPRECHAUN_TYPE) {
            Pet* pet = h.pets.store.create(u.id, type, 0, name, pet_now_s());
            if (pet) std::get<Gnome>(pet->kind).look = gnome_look(type);
            return open_package(h, u, *room, item_id, pet), true;
        }
        h.pets.types.fetch(type, [&h, user_id = u.id, room_id = room->id, item_id, type, name](bool, PetTypeStore::Type t) {
            User* u = h.users.find_by_id(user_id);
            Room* room = u && u->room && u->room->id == room_id ? u->room : nullptr;
            if (!room) return;
            Pet* pet = t ? h.pets.store.create(u->id, type, random_below(t->race_count + 1), name, pet_now_s()) : nullptr;
            open_package(h, *u, *room, item_id, pet);
        });
        return true;
    }
    send(c, PetPackageResultComposer{item_id, PetPackageResultComposer::CLOSE_WIDGET, ""});
    return true;
}

// [int32 nest][str name][int32 pet][int32 pet]: Arcturus's ConfirmPetBreedingEvent: the nest shows it is breeding (state 2). The
// offspring needs the two pets in the nest, which do not go into one yet.
bool on_confirm_pet_breeding(Hotel& h, Connection& c, Reader& r) {
    const int32_t item_id = r.i32();
    r.str();
    r.i32();
    r.i32();
    if (!r.ok()) return false;
    if (RoomItem* item = nest(c, item_id)) {
        item->extradata = "2";
        h.rooms.changed(*c.user->room);
        update_item(*c.user->room, *item);
    }
    return true;
}

// [int32 nest]: Arcturus's StopBreedingEvent: the nest is empty again (state 0).
bool on_cancel_pet_breeding(Hotel& h, Connection& c, Reader& r) {
    const int32_t item_id = r.i32();
    if (!r.ok()) return false;
    if (RoomItem* item = nest(c, item_id)) {
        item->extradata = "0";
        h.rooms.changed(*c.user->room);
        update_item(*c.user->room, *item);
    }
    return true;
}

}  // namespace hotel
