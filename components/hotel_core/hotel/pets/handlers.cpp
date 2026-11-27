// The pet handlers, as Arcturus's rooms/pets, inventory and catalog events.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>

#include "core/clock.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/pets/pets.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/users/users.hpp"
#include "hotel/items/definitions.hpp"

namespace hotel {

int64_t pet_now_s() { return core::now_us() / core::US_PER_S; }

std::pair<int32_t, int32_t> tile_in_front(int32_t x, int32_t y, int32_t rotation) {
    constexpr int32_t DX[] = {0, 1, 1, 1, 0, -1, -1, -1}, DY[] = {-1, -1, 0, 1, 1, 1, 0, -1};
    const int32_t r = ((rotation % 8) + 8) % 8;
    return {x + DX[r], y + DY[r]};
}

bool open_tile(const Room& room, int32_t x, int32_t y) {
    return room.model_data && is_tile(*room.model_data, x, y) && tile_state(room, x, y) == TileState::Open;
}

PetInRoom pet_in_room(Hotel& h, Room& room, int32_t pet_id) {
    RoomUnit* unit = room.pet_unit(pet_id);
    Pet* pet = unit ? h.pets.store.find(pet_id) : nullptr;
    return pet ? PetInRoom{pet, unit} : PetInRoom{};
}

std::string_view pet_owner_name(const Hotel& h, const Pet& pet) {
    const User* owner = h.users.find_by_id(pet.owner_id);
    return owner ? owner->username() : std::string_view{};
}

void send_unit_status(Room& room, const RoomUnit& unit) { send_room(room, RoomUserStatusComposer{std::span<const RoomUnit>{&unit, 1}}); }

void definition_named(Hotel& h, User& u, std::string name,
                      std::function<void(Hotel&, User&, const std::shared_ptr<const items::ItemDefinition>&)> done) {
    query_for(h, u, {{"HGET", "furni:by_name", std::move(name)}}, [done = std::move(done)](Hotel& h, User& u, core::redis::Result& res) {
        int32_t id = 0;
        if (!res.ok || res.replies.empty() || !res.replies[0].is_bulk()) return;
        const std::string& s = res.replies[0].str;
        if (const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), id); ec != std::errc{} || id <= 0) return;
        h.item_definitions.fetch({id}, [&h, user_id = u.id, done](bool, std::vector<items::Definition>& defs) {
            if (User* u = h.users.find_by_id(user_id); u && !defs.empty() && defs[0]) done(h, *u, defs[0]);
        });
    });
}

namespace {

// Java's String.length of UTF-8 text: its UTF-16 units.
size_t utf16_length(std::string_view s) {
    size_t n = 0;
    for (size_t i = 0; i < s.size(); i++) {
        const auto c = static_cast<unsigned char>(s[i]);
        if ((c & 0xC0) == 0x80) continue;
        n += c >= 0xF0 ? 2 : 1;
    }
    return n;
}

// StringUtils.isAlphanumeric: every character a letter or a digit. Past ASCII, Latin-1's letters (but × and ÷) and every
// character beyond count as letters, which most there are.
bool alphanumeric(std::string_view s) {
    if (s.empty()) return false;
    for (size_t i = 0; i < s.size(); i++) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            if (!std::isalnum(c)) return false;
        } else if (c == 0xC2) {
            if (i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) != 0xAA && static_cast<unsigned char>(s[i + 1]) != 0xB5 &&
                static_cast<unsigned char>(s[i + 1]) != 0xBA)
                return false;  // Latin-1's symbols, but ª, µ and º
        } else if (c == 0xC3) {
            if (i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) == 0x97 || static_cast<unsigned char>(s[i + 1]) == 0xB7))
                return false;
        }
    }
    return true;
}

void send_training_panel(Connection& c, const Pet& pet, const PetType& type) {
    send(c, PetTrainingPanelComposer{pet.id, pet.level(), type.commands});
}

}  // namespace

bool on_pets_inventory(Hotel& h, Connection& c, Reader&) {
    std::vector<const Pet*> pets;
    for (const Pet* p : h.pets.store.inventory_of(c.user->id)) pets.push_back(p);
    send(c, PetsInventoryComposer{std::move(pets)});
    return true;
}

// [int32 pet][int32 x][int32 y]: Arcturus's PetPlaceEvent. Who is not the room's owner places the pet in front of them, as does
// anyone at (0, 0); where that is no free tile, on their own tile, or else the door.
bool on_place_pet(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    const int32_t x = r.i32(), y = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me || !room->model_data) return true;
    User& u = *c.user;
    const bool staff = u.rank().any_room_owner == Access::Yes || u.rank().place_furni == Access::Yes;
    if (u.id != room->owner_id && !room->allow_pets && !staff)
        return send(c, PetIntComposer{packets::out::PET_PLACING_ERROR, PetIntComposer::FORBIDDEN_IN_FLAT}), true;
    Pet* pet = h.pets.store.find(pet_id);
    if (!pet || pet->owner_id != u.id || pet->room_id != 0) return true;
    const auto pets = std::ranges::count_if(room->units, [](const RoomUnit& x) { return !x.is_user(); });
    if (pets >= MAX_PETS_IN_ROOM && u.rank().unlimited_pets != Access::Yes)
        return send(c, PetIntComposer{packets::out::PET_PLACING_ERROR, PetIntComposer::MAX_PETS}), true;
    int32_t tx = x, ty = y;
    if ((x == 0 && y == 0) || !is_room_owner(*room, u)) {
        std::tie(tx, ty) = tile_in_front(me->x, me->y, me->body_rotation);
        if (!open_tile(*room, tx, ty)) {
            send(c, PetIntComposer{packets::out::PET_PLACING_ERROR, PetIntComposer::NO_FREE_TILES});
            tx = me->x, ty = me->y;
            if (!open_tile(*room, tx, ty)) tx = room->model_data->door_x(), ty = room->model_data->door_y();
        }
    }
    if (!open_tile(*room, tx, ty) || stack_height(*room, tx, ty) < 0)
        return send(c, PetIntComposer{packets::out::PET_PLACING_ERROR, PetIntComposer::TILE_NOT_FREE}), true;
    pet->room_id = room->id;
    pet->x = tx;
    pet->y = ty;
    pet->z = tile_stack_height(*room, tx, ty);
    pet->rotation = 0;  // a new unit faces north; sitting, it only turns its head to its owner
    const int32_t me_x = me->x, me_y = me->y;  // the new unit may move the units
    RoomUnit& unit = add_pet_unit(h, *room, *pet);
    unit.statuses.emplace_back("sit", "0");
    if (const int32_t look = rotation_towards(tx, ty, me_x, me_y); std::abs(look - unit.body_rotation) <= 1) unit.head_rotation = look;
    h.pets.store.changed(*pet);
    send_room(*room, RoomPetsComposer{{{*pet, unit, pet_owner_name(h, *pet)}}, pet_now_s()});
    send(c, PetIntComposer{packets::out::PET_REMOVED, pet->id});
    return true;
}

// [int32 pet]: Arcturus's PetPickupEvent. The room's owner picks it up, into the pet's owner's inventory. (Arcturus also lets a
// user whose id is the pet's do it, which it means for the pet's owner; but its owner cannot, in someone else's room.)
bool on_pickup_pet(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    User& u = *c.user;
    if (!pet || !is_room_owner(*room, u)) return true;
    if (u.rank().unlimited_pets != Access::Yes && h.pets.store.inventory_size(u.id) >= MAX_PETS_IN_INVENTORY) {
        alert(u, "You've reached the maximum amount of pets in your inventory! The Limit is " + std::to_string(MAX_PETS_IN_INVENTORY) +
                     "!");
        return true;
    }
    return_pet(h, *room, *pet);
    return true;
}

// [int32 pet][int32 x][int32 y][int32 rotation]: Arcturus's MovePetEvent, for who has rights: the pet stands there, at the floor's
// height, at once.
bool on_move_pet(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    const int32_t x = r.i32(), y = r.i32(), rotation = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me || !room->model_data || !has_rights(*room, *c.user)) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    const RoomModel& m = *room->model_data;
    if (!pet || x < 0 || y < 0 || x >= m.width() || y >= m.height()) return true;
    unit->x = unit->prev_x = unit->goal_x = x;
    unit->y = unit->prev_y = unit->goal_y = y;
    unit->path.clear();
    unit->z = unit->prev_z = is_tile(m, x, y) ? height_at(m, x, y) : 0;
    unit->head_rotation = unit->body_rotation = rotation % 8 < 0 ? 0 : rotation % 8;
    pet->x = x, pet->y = y, pet->z = unit->z, pet->rotation = unit->body_rotation;
    send_room(*room, RoomUserStatusComposer{std::span<const RoomUnit>{unit, 1}});
    h.pets.store.changed(*pet);
    return true;
}

// [int32 pet]: Arcturus's RequestPetInformationEvent.
bool on_pet_info(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    if (!pet) return true;
    Riding riding;
    if (const Horse* horse = pet->horse()) {
        const RoomUnit* rider = rider_of(*room, pet->id);
        riding.can_ride = horse->saddle && (!rider || pet->owner_id == c.user->id);
        riding.riding = rider == me;
    }
    const int64_t t = pet_now_s();
    send(c, PetInformationComposer{*pet, pet_owner_name(h, *pet), int32_t((t - pet->created_s) / (24 * 60 * 60)), t, riding});
    return true;
}

// [int32 pet]: Arcturus's RequestPetTrainingPanelEvent, for any pet in the room.
bool on_pet_training_panel(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    if (!pet) return true;
    if (pet->life.type) return send_training_panel(c, *pet, *pet->life.type), true;
    h.pets.types.fetch(pet->type, [&h, user_id = c.user->id, pet_id](bool, PetTypeStore::Type type) {
        User* u = h.users.find_by_id(user_id);
        const Pet* pet = h.pets.store.find(pet_id);
        if (u && pet && type) send_to(*u, PetTrainingPanelComposer{pet->id, pet->level(), type->commands});
    });
    return true;
}

// [int32 pet]: Arcturus's ScratchPetEvent. With respect left to give, the user walks up to the pet, and respects it there.
bool on_respect_pet(Hotel& h, Connection& c, Reader& r) {
    const int32_t pet_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me || !room->model_data) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    User& u = *c.user;
    if (!pet || u.pet_respect_points_to_give() == 0) return true;
    // Arcturus's getClosestAdjacentTile: of the open tiles around the pet, with no user on them but this one, the nearest.
    constexpr int32_t AROUND[] = {4, 0, 2, 6, 1, 7, 3, 5};
    std::optional<std::pair<int32_t, int32_t>> goal;
    double best = 0;
    for (const int32_t rotation : AROUND) {
        const auto [tx, ty] = tile_in_front(unit->x, unit->y, rotation);
        if (!open_tile(*room, tx, ty)) continue;
        const bool mine = me->x == tx && me->y == ty;
        if (!mine && std::ranges::any_of(room->users(), [&](const RoomUnit& x) { return x.x == tx && x.y == ty; })) continue;
        const double d = std::hypot(double(tx - me->x), double(ty - me->y));
        if (!goal || d < best) goal = {tx, ty}, best = d;
    }
    if (!goal) return true;
    walk_to(*room, *me, goal->first, goal->second);
    if (me->x == goal->first && me->y == goal->second) return respect_pet(h, *room, u, *pet), true;
    std::erase_if(h.pets.walks_up, [&u](const PetWalkUp& w) { return w.user_id == u.id; });
    h.pets.walks_up.push_back({PetWalkUp::To::Respect, room->id, u.id, pet->id, goal->first, goal->second});
    return true;
}

// [int32 item][int32 pet]: Arcturus's PetUseItemEvent, of a product in the room on a horse or a monster plant. (Arcturus lets anyone
// in the room use anyone's product on anyone's pet; here the product is the user's.)
bool on_use_pet_product(Hotel& h, Connection& c, Reader& r) {
    const int32_t item_id = r.i32();
    const int32_t pet_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me) return true;
    RoomItem* item = find_item(*room, item_id);
    if (!item || !item->definition || item->owner_id != c.user->id) return true;
    const auto [pet, unit] = pet_in_room(h, *room, pet_id);
    if (!pet) return true;
    if (pet->horse()) use_on_horse(h, *room, *item, *pet, *unit);
    else if (pet->plant()) use_on_plant(h, *room, *c.user, *item, *pet, *unit);
    return true;
}

// [str product]: Arcturus's RequestPetBreedsEvent, for "a0 pet<type>": the type's races, in pet_breeds' order; nothing for another
// product, or a type with none.
bool on_pet_palettes(Hotel& h, Connection& c, Reader& r) {
    const std::string product(r.str());
    if (!r.ok()) return false;
    if (!product.starts_with("a0 pet")) return true;
    // Java's split("t")[1]: what is between the first 't' and the next.
    const size_t t = product.find('t');
    const std::string_view digits = std::string_view(product).substr(t + 1, product.find('t', t + 1) - t - 1);
    int32_t type = 0;
    if (const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), type);
        ec != std::errc{} || end != digits.data() + digits.size())
        return true;
    query_for(h, *c.user, {{"HGET", pet_type_key(type), "races"}}, [product](Hotel&, User& u, core::redis::Result& res) {
        if (!res.ok || res.replies.empty() || !res.replies[0].is_bulk() || res.replies[0].str.empty()) return;
        std::vector<PetRace> races;
        std::string_view all = res.replies[0].str;
        while (!all.empty()) {
            const size_t semi = all.find(';');
            std::string_view one = all.substr(0, semi);
            all = semi == std::string_view::npos ? std::string_view{} : all.substr(semi + 1);
            int32_t v[5] = {};
            for (int32_t& x : v) {
                const size_t colon = one.find(':');
                const std::string_view part = one.substr(0, colon);
                std::from_chars(part.data(), part.data() + part.size(), x);
                one = colon == std::string_view::npos ? std::string_view{} : one.substr(colon + 1);
            }
            races.push_back({v[0], v[1], v[2], v[3] != 0, v[4] != 0});
        }
        send_to(u, PetPalettesComposer{product, std::move(races)});
    });
    return true;
}

// [str name]: Arcturus's CheckPetNameEvent: its length, then its characters.
bool on_check_pet_name(Hotel&, Connection& c, Reader& r) {
    const std::string name(r.str());
    if (!r.ok()) return false;
    const size_t length = utf16_length(name);
    if (length < size_t(PET_NAME_MIN))
        send(c, PetNameResultComposer{PetNameResultComposer::TOO_SHORT, std::to_string(PET_NAME_MIN)});
    else if (length > size_t(PET_NAME_MAX))
        send(c, PetNameResultComposer{PetNameResultComposer::TOO_LONG, std::to_string(PET_NAME_MAX)});
    else if (!alphanumeric(name))
        send(c, PetNameResultComposer{PetNameResultComposer::FORBIDDEN_CHAR, name});
    else
        send(c, PetNameResultComposer{PetNameResultComposer::OK, name});
    return true;
}

}  // namespace hotel
