// host_test: link hotel_core
// Host tests for pets (hotel/pets): levels, a type read from Redis's hash, a pet's record, a pet loaded with its room before the
// users and shown after the furniture, its information and training panel, respecting it (walking up to it first), picking it up,
// placing it again and moving it, a removed room's pets going back to their owner, a tired pet lying down, and the name check; the
// kinds of pets' looks, names and records, riding a horse and walking on it, and a monster plant dying. Run with
// scripts/host_test.sh.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "cJSON.h"
#include "core/clock.hpp"
#include "helpers.hpp"
#include "hotel/pets/pets.hpp"
#include "hotel/pets/record.hpp"
#include "hotel/rooms/models.hpp"

namespace {

namespace in = hotel::packets::in;
using hotel::Pet;
using hotel::User;

void send_from(int fd, uint16_t header, const std::vector<uint8_t>& body) {
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
    fake::run_posted();
}

User* online(int fd, const char* name) {
    CHECK(login(fd, token_for(name)));
    fake::run_posted();
    User* u = g_hotel.users.find_by_username(name);
    CHECK(u != nullptr);
    if (u) u->nux = false;
    return u;
}

void enter(int fd, int32_t room_id) {
    std::vector<uint8_t> b = i32_body(room_id);
    put_str(b, "");
    send_from(fd, in::ROOM_ENTER, b);
    send_from(fd, in::FURNITURE_ALIASES, {});
}

std::vector<uint8_t> ints(std::initializer_list<int32_t> vs) {
    std::vector<uint8_t> b;
    for (int32_t v : vs) put_i32(b, v);
    return b;
}

int64_t now_s() { return core::now_us() / core::US_PER_S; }

void levels() {
    CHECK(hotel::pet_level(0) == 1 && hotel::pet_level(99) == 1 && hotel::pet_level(100) == 2 && hotel::pet_level(51899) == 19);
    CHECK(hotel::pet_level(51900) == 20 && hotel::pet_level(1000000) == 20 && hotel::pet_max_energy(3) == 300);
}

void type_from_redis() {
    using core::resp::Reply;
    const auto bulk = [](std::string s) {
        Reply r;
        r.type = Reply::Type::Bulk;
        r.str = std::move(s);
        return r;
    };
    Reply hash;
    hash.type = Reply::Type::Array;
    for (const char* s : {"name", "Dog", "random", "", "happy", "wav;sit", "commands", "46:20,0:1,1:1,x:2", "vocal:GENERIC_HAPPY",
                          "woof\nwag", "vocal:NOT_A_KIND", "?"})
        hash.items.push_back(bulk(s));
    const auto t = hotel::PetType::parse(0, hash);
    CHECK(t != nullptr);
    if (!t) return;
    CHECK(t->name == "Dog" && t->random_actions == std::vector<std::string>{""} && t->happy_actions.size() == 2);
    CHECK(t->commands.size() == 3 && t->commands[0].id == 46 && t->commands[0].level == 20 && t->commands[2].id == 1);
    CHECK(t->vocals[size_t(hotel::PetVocal::GenericHappy)] == (std::vector<std::string>{"woof", "wag"}));
    Reply empty;
    empty.type = Reply::Type::Array;
    CHECK(!hotel::PetType::parse(0, empty) && !hotel::PetType::parse(0, Reply{}));
}

void record_round_trip() {
    Pet p;
    p.owner_id = 7;
    p.name = "Rex";
    p.type = 3;
    p.race = 4;
    p.color = "ABCDEF";
    p.experience = 150;
    p.energy = 120;
    p.happiness = 50;
    p.respect = 2;
    p.hunger = 30;
    p.thirst = 40;
    p.created_s = 1000;
    p.x = 3;
    p.y = 4;
    p.z = 1.5;
    p.rotation = 6;
    cJSON* o = cJSON_CreateObject();
    hotel::pet_to_record(p, o);
    Pet q;
    hotel::pet_from_record(g_hotel, o, q);
    cJSON_Delete(o);
    CHECK(q.owner_id == 7 && q.room_id == 0 && q.name == "Rex" && q.type == 3 && q.race == 4 && q.color == "ABCDEF");
    CHECK(q.experience == 150 && q.energy == 120 && q.happiness == 50 && q.respect == 2 && q.hunger == 30 && q.thirst == 40);
    CHECK(q.created_s == 1000 && q.x == 3 && q.y == 4 && q.z == 1.5 && q.rotation == 6);
}

// A horse's, a monster plant's and a gnome's looks and names, and their records.
void kinds() {
    Pet horse;
    horse.type = hotel::HORSE_TYPE;
    horse.color = "FFFFFF";
    horse.kind = hotel::pet_kind_of(horse.type);
    CHECK(hotel::pet_figure(horse) == "15 0 FFFFFF 2 2 -1 0 3 -1 0");
    horse.horse()->saddle = true;
    horse.horse()->hair_style = 102;
    horse.horse()->hair_color = 50;
    horse.horse()->saddle_definition = 4221;
    CHECK(hotel::pet_figure(horse) == "15 0 FFFFFF 3 2 102 50 3 102 50 4 9 0");

    Pet plant;
    plant.type = hotel::MONSTER_PLANT_TYPE;
    plant.name = "ignored";
    plant.kind = hotel::pet_kind_of(plant.type);
    CHECK(plant.shown_name() == "Aenueus" && plant.plant()->rarity() == 0);
    CHECK(hotel::pet_figure(plant) == "16 0 FFFFFF 5 0 -1 10 1 0 0 2 0 0 3 0 0 4 0 0");
    hotel::MonsterPlant& m = *plant.plant();
    m.body = 8;  // Abysswirl, 5
    m.hue = 4;   // Cyaneus, 5
    m.mouth = 2;
    m.eyes_color = 9;
    m.death_s = 5000;
    m.can_breed = false;
    CHECK(plant.shown_name() == "Cyaneus Abysswirl" && m.rarity() == 10);
    CHECK(hotel::pet_figure(plant) == "16 0 FFFFFF 5 0 -1 10 1 8 4 2 2 0 3 0 0 4 0 9");
    CHECK(m.dead(5000) && !m.dead(4999) && plant.energy_at(4000) == 1000 && plant.energy_at(6000) == 100);

    Pet gnome;
    gnome.type = hotel::GNOME_TYPE;
    gnome.kind = hotel::pet_kind_of(gnome.type);
    std::get<hotel::Gnome>(gnome.kind).look = "5 0 -1 1 1 101 3";
    CHECK(hotel::pet_figure(gnome) == "26 0 FFFFFF 5 0 -1 1 1 101 3" && !gnome.horse() && !gnome.plant());

    for (const Pet* p : {&horse, &plant, &gnome}) {
        cJSON* o = cJSON_CreateObject();
        hotel::pet_to_record(*p, o);
        Pet q;
        q.type = 0;
        hotel::pet_from_record(g_hotel, o, q);
        cJSON_Delete(o);
        CHECK(q.kind.index() == p->kind.index() && hotel::pet_figure(q) == hotel::pet_figure(*p));
        if (p->plant()) CHECK(q.plant()->death_s == 5000 && !q.plant()->can_breed);
        if (p->horse()) CHECK(q.horse()->saddle_definition == 4221);
    }
}

// A horse ridden: its owner may let anyone ride it; walking up to it, its owner gets on, walks on it with it, and gets off. A dead
// monster plant shows it.
void horses_and_plants() {
    begin();
    User* ann = online(90, "ann");
    if (!ann) return end({90});
    auto model = hotel::RoomModel::parse("ride_model", "0|0|2|0|00000\r\n00000\r\n00000\r\n00000\r\n00000");
    if (!model) {
        CHECK(false);
        return end({90});
    }
    hotel::cache_room_model(model);
    hotel::Room* room = g_hotel.rooms.create(ann->id, ann->username(), "Stable", "", "ride_model", 1, 25, 0);
    if (!room) {
        CHECK(false);
        return end({90});
    }
    Pet* star = g_hotel.pets.store.create(ann->id, hotel::HORSE_TYPE, 0, "Star", now_s());
    Pet* fern = g_hotel.pets.store.create(ann->id, hotel::MONSTER_PLANT_TYPE, 0, "", now_s() - 100000);
    if (!star || !fern) {
        CHECK(false);
        return end({90});
    }
    g_hotel.pets.store.set_room(*star, room->id);
    g_hotel.pets.store.set_room(*fern, room->id);
    CHECK(g_hotel.pets.store.indexes_hold());
    star->x = star->y = 3;
    star->rotation = 2;
    fern->x = fern->y = 0;
    fern->plant()->death_s = 0;  // long dead
    const int32_t star_id = star->id, fern_id = fern->id;
    enter(90, room->id);

    send_from(90, in::PET_RIDE_SETTINGS, i32_body(star_id));
    CHECK(sent_with(90, out::PET_FIGURE_UPDATE) && star->horse()->anyone_can_ride);

    send_from(90, in::PET_RIDE, i32_body(star_id));
    const hotel::RoomUnit* me = room->unit_of(*ann);
    bool mounted = me && me->riding_pet == star_id;
    for (int i = 0; i < 20 && !mounted; i++) {
        fake::sent.clear();
        fake::now_us += 500 * 1000;
        hotel::cycle_rooms(g_hotel);
        fake::run_posted();
        me = room->unit_of(*ann);
        mounted = me && me->riding_pet == star_id;
    }
    const hotel::RoomUnit* horse = room->pet_unit(star_id);
    CHECK(mounted && horse && me->x == horse->x && me->y == horse->y && me->z == horse->z + 1 && me->effect == 77);
    CHECK(star->life.task == hotel::PetTask::Ridden && hotel::rider_of(*room, star_id) == me);

    // Walking on it: the horse goes along, a unit lower.
    send_from(90, in::WALK, ints({0, 4}));
    for (int i = 0; i < 12; i++) {
        fake::now_us += 500 * 1000;
        hotel::cycle_rooms(g_hotel);
        fake::run_posted();
    }
    me = room->unit_of(*ann);
    horse = room->pet_unit(star_id);
    CHECK(me && horse && me->x == 0 && me->y == 4 && horse->x == 0 && horse->y == 4 && me->z == horse->z + 1);

    // Off it again: no effect, at the horse's height, a step aside; the horse free.
    send_from(90, in::PET_RIDE, i32_body(star_id));
    me = room->unit_of(*ann);
    CHECK(me && me->riding_pet == 0 && me->effect == 0 && star->life.task == hotel::PetTask::Free && sent_with(90, out::ROOM_USER_EFFECT));

    // The dead plant shows it ("rip"), once.
    const hotel::RoomUnit* plant = room->pet_unit(fern_id);
    CHECK(plant && fern->plant()->died && plant->statuses.size() == 1 && plant->statuses[0].first == "rip");

    const int32_t id = room->id;
    hotel::eject_all(g_hotel, *room);
    g_hotel.rooms.remove(id);
    fake::run_posted();
    CHECK(star->room_id == 0 && fern->room_id == 0);
    g_hotel.pets.store.remove(star_id);  // out of ann's inventory, for the tests after
    g_hotel.pets.store.remove(fern_id);
    fake::run_posted();
    end({90});
}

void in_a_room() {
    begin();
    User* ann = online(90, "ann");
    User* ben = online(91, "ben");
    if (!ann || !ben) return end({90, 91});
    auto model = hotel::RoomModel::parse("pet_model", "0|0|2|0|00000\r\n00000\r\n00000\r\n00000\r\n00000");
    CHECK(model != nullptr);
    if (!model) return end({90, 91});
    hotel::cache_room_model(model);
    hotel::Room* room = g_hotel.rooms.create(ann->id, ann->username(), "Ann's", "", "pet_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({90, 91});
    Pet* rex = g_hotel.pets.store.restore(5);
    CHECK(rex != nullptr);
    if (!rex) return end({90, 91});
    rex->owner_id = ann->id;
    rex->room_id = room->id;
    rex->name = "Rex";
    rex->color = "FFFFFF";
    rex->x = rex->y = 3;
    rex->rotation = 2;
    rex->created_s = now_s() - 86400;

    // The pet is loaded with the room, numbered before ben, and shown after the floor items.
    enter(91, room->id);
    const std::vector<uint16_t> sent = headers_sent_to(91);
    const auto floor = std::ranges::find(sent, out::ROOM_FLOOR_ITEMS);
    CHECK(floor != sent.end() && floor + 2 < sent.end() && floor[1] == out::ROOM_USERS && floor[2] == out::ROOM_USER_STATUS);
    CHECK(room->units.size() == 2 && room->units[0].pet_id == 5 && room->units[0].id == 0 && room->units[1].id == 1);
    CHECK(room->user_count() == 1 && room->pet_owners_shown == std::vector<int32_t>{ann->id});
    for (const fake::Sent& s : fake::sent) {
        if (s.conn != 91 || header_of(s) != out::ROOM_USERS) continue;
        BodyReader r{s.bytes};
        if (r.i32() != 1 || r.i32() != 5) continue;  // the pets' RoomUsers
        CHECK(r.str() == "Rex" && r.str().empty() && r.str() == "0 0 FFFFFF 2 2 -1 0 3 -1 0" && r.i32() == 0 && r.i32() == 3);
        CHECK(r.i32() == 3 && r.str() == "0.0" && r.i32() == 0 && r.i32() == 2 && r.i32() == 0 && r.i32() == ann->id && r.str() == "ann");
    }

    // Its information, and what it can be taught: by level, those of its level enabled.
    send_from(91, in::PET_INFO, i32_body(5));
    if (const fake::Sent* s = sent_with(91, out::PET_INFO)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 5 && r.str() == "Rex" && r.i32() == 1 && r.i32() == 20 && r.i32() == 0 && r.i32() == 100 && r.i32() == 100);
        CHECK(r.i32() == 100 && r.i32() == 100 && r.i32() == 100 && r.i32() == 0 && r.i32() == ann->id && r.i32() == 2 &&
              r.str() == "ann");
    } else {
        CHECK(false);
    }
    auto type = std::make_shared<hotel::PetType>();
    type->commands = {{0, 1}, {2, 2}, {1, 1}, {46, 20}};
    type->vocals[size_t(hotel::PetVocal::Tired)] = {"yawn"};
    type->vocals[size_t(hotel::PetVocal::Sleeping)] = {"zzz"};
    rex->life.type = type;
    rex->life.walk_after_s = now_s() + 1000;  // stays where it is
    send_from(91, in::PET_TRAINING_PANEL, i32_body(5));
    if (const fake::Sent* s = sent_with(91, out::PET_TRAINING_PANEL)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 5 && r.i32() == 4 && r.i32() == 0 && r.i32() == 1 && r.i32() == 2 && r.i32() == 46);
        CHECK(r.i32() == 2 && r.i32() == 0 && r.i32() == 1 && r.at_end());
    } else {
        CHECK(false);
    }

    // ben may not pick it up; he respects it, walking up to it first.
    send_from(91, in::PET_PICKUP, i32_body(5));
    CHECK(fake::sent.empty() && rex->room_id == room->id);
    send_from(91, in::PET_RESPECT, i32_body(5));
    CHECK(!sent_with(91, out::PET_RESPECTED) && g_hotel.pets.walks_up.size() == 1);
    bool respected = false;
    for (int i = 0; i < 20 && !respected; i++) {
        fake::sent.clear();
        fake::now_us += 500 * 1000;
        hotel::cycle_rooms(g_hotel);
        fake::run_posted();
        respected = sent_with(91, out::PET_RESPECTED) != nullptr;
    }
    CHECK(respected && sent_with(91, out::PET_EXPERIENCE) && rex->respect == 1 && rex->experience == 10);
    CHECK(ben->pet_respect_points_to_give() == 2 && g_hotel.pets.walks_up.empty());
    const hotel::RoomUnit* ben_unit = room->unit_of(*ben);
    CHECK(ben_unit && std::abs(ben_unit->x - 3) <= 1 && std::abs(ben_unit->y - 3) <= 1);

    // ann, the owner, picks it up, into her inventory, and places it again.
    enter(90, room->id);
    send_from(90, in::PET_PICKUP, i32_body(5));
    CHECK(sent_with(90, out::ROOM_USER_REMOVE) && sent_with(91, out::ROOM_USER_REMOVE) && sent_with(90, out::PET_ADDED));
    CHECK(rex->room_id == 0 && !room->pet_unit(5) && room->units.size() == 2);
    send_from(90, in::PETS_INVENTORY, {});
    if (const fake::Sent* s = sent_with(90, out::PETS_INVENTORY)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.i32() == 1 && r.i32() == 1 && r.i32() == 5 && r.str() == "Rex");
    }
    send_from(91, in::PET_PLACE, ints({5, 2, 2}));  // not his room, which does not allow pets
    CHECK(headers_sent_to(91) == std::vector<uint16_t>{out::PET_PLACING_ERROR} && rex->room_id == 0);
    send_from(90, in::PET_PLACE, ints({5, 2, 2}));
    CHECK(sent_with(90, out::ROOM_USERS) && sent_with(91, out::ROOM_USERS) && sent_with(90, out::PET_REMOVED));
    const hotel::RoomUnit* unit = room->pet_unit(5);
    CHECK(rex->room_id == room->id && unit && unit->x == 2 && unit->y == 2 && unit->id == 3);

    // Moving it takes rights.
    send_from(91, in::PET_MOVE, ints({5, 4, 4, 2}));
    CHECK(fake::sent.empty());
    send_from(90, in::PET_MOVE, ints({5, 4, 4, 2}));
    unit = room->pet_unit(5);
    CHECK(sent_with(91, out::ROOM_USER_STATUS) && unit && unit->x == 4 && unit->y == 4 && unit->body_rotation == 2);

    // Tired, it lies down where it is, and sleeps; with no bed under it, the lying shows for a tick.
    rex->life.type = type;
    rex->life.chat_after_s = 0;
    rex->life.walk_after_s = now_s() + 1000;
    rex->energy = 5;
    fake::sent.clear();
    fake::now_us += 500 * 1000;
    hotel::cycle_rooms(g_hotel);
    fake::run_posted();
    unit = room->pet_unit(5);
    CHECK(rex->life.task == hotel::PetTask::Down && unit && !unit->statuses.empty() && unit->statuses.back().first == "lay");
    CHECK(sent_with(91, out::ROOM_USER_TALK) != nullptr);
    fake::now_us += 500 * 1000;
    hotel::cycle_rooms(g_hotel);
    unit = room->pet_unit(5);
    CHECK(unit && std::ranges::none_of(unit->statuses, [](const auto& s) { return s.first == "lay"; }) && rex->energy > 5);

    // The room removed: the pet back to ann.
    const int32_t id = room->id;
    hotel::eject_all(g_hotel, *room);
    fake::sent.clear();
    g_hotel.rooms.remove(id);
    fake::run_posted();
    CHECK(rex->room_id == 0 && sent_with(90, out::PET_ADDED) != nullptr);
    end({90, 91});
}

// PetStore finds an owner's inventory and a room's pets from its indexes, in id order, through create, set_room, remove and restore.
void pet_indexes() {
    hotel::PetStore store;
    const auto ids = [](const std::vector<Pet*>& pets) {
        std::vector<int32_t> out;
        for (const Pet* p : pets) out.push_back(p->id);
        return out;
    };
    Pet* a = store.create(1, 0, 0, "a", 0);
    Pet* b = store.create(2, 0, 0, "b", 0);
    Pet* c = store.create(1, 0, 0, "c", 0);
    CHECK(a && b && c);
    if (!a || !b || !c) return;
    CHECK((ids(store.inventory_of(1)) == std::vector<int32_t>{a->id, c->id}) && store.inventory_size(1) == 2);
    CHECK(store.in_room(9).empty() && store.in_room(0).empty());
    store.set_room(*c, 9);
    store.set_room(*b, 9);
    CHECK((ids(store.inventory_of(1)) == std::vector<int32_t>{a->id}) && store.inventory_size(1) == 1 && store.inventory_size(2) == 0);
    CHECK((ids(store.in_room(9)) == std::vector<int32_t>{b->id, c->id}));  // by id, not as placed
    store.set_room(*c, 4);
    CHECK((ids(store.in_room(9)) == std::vector<int32_t>{b->id}) && (ids(store.in_room(4)) == std::vector<int32_t>{c->id}));
    store.set_room(*b, 0);
    CHECK(store.in_room(9).empty() && (ids(store.inventory_of(2)) == std::vector<int32_t>{b->id}));
    store.remove(c->id);
    CHECK(store.in_room(4).empty() && store.indexes_hold());
    // Restored pets are filled in after they are made: the indexes catch up when next asked.
    Pet* r = store.restore(20);
    CHECK(r != nullptr);
    if (!r) return;
    r->owner_id = 1;
    r->room_id = 9;
    CHECK((ids(store.in_room(9)) == std::vector<int32_t>{20}) && (ids(store.inventory_of(1)) == std::vector<int32_t>{a->id}));
    store.set_room(*r, 0);
    CHECK((ids(store.inventory_of(1)) == std::vector<int32_t>{a->id, 20}) && store.indexes_hold());
}

void name_check() {
    begin();
    online(92, "cid");
    const auto result = [](std::string_view name) {
        send_from(92, in::PET_NAME_CHECK, str_body(name));
        const fake::Sent* s = sent_with(92, out::PET_NAME_RESULT);
        if (!s) return std::pair<int32_t, std::string>{-1, ""};
        BodyReader r{s->bytes};
        const int32_t code = r.i32();
        return std::pair<int32_t, std::string>{code, r.str()};
    };
    CHECK(result("ab") == (std::pair<int32_t, std::string>{2, "3"}));
    CHECK(result("abcdefghijklmnop") == (std::pair<int32_t, std::string>{1, "15"}));
    CHECK(result("Rex!") == (std::pair<int32_t, std::string>{3, "Rex!"}));
    CHECK(result("Rex 2") == (std::pair<int32_t, std::string>{3, "Rex 2"}));
    CHECK(result("Rëx") == (std::pair<int32_t, std::string>{0, "Rëx"}));
    CHECK(result("Rex2") == (std::pair<int32_t, std::string>{0, "Rex2"}));
    end({92});
}

}  // namespace

int main() {
    return run_tests({{"levels", levels},
                      {"type_from_redis", type_from_redis},
                      {"record_round_trip", record_round_trip},
                      {"kinds", kinds},
                      {"horses_and_plants", horses_and_plants},
                      {"in_a_room", in_a_room},
                      {"pet_indexes", pet_indexes},
                      {"name_check", name_check}});
}
