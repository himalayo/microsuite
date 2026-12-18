#include "hotel/rooms/record.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "core/config.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/items.hpp"
#include "hotel/common/record.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using namespace record;

void save_visits(Hotel&, const UserSaving& e) {
    add_objects(e.record, "room_visits", e.user.room_visits, [](cJSON* x, const User::RoomVisit& v) {
        add(x, "room", v.room_id);
        add_time(x, "at", v.at_s);
    });
}

void load_visits(Hotel&, const UserLoading& e) {
    User& u = e.user;
    u.room_visits.clear();
    each_object(e.record, "room_visits", [&u](const cJSON* v) {
        const int32_t room = int32(v, "room", 0);
        if (room > 0 && u.room_visits.size() < User::MAX_ROOM_VISITS) u.room_visits.push_back({room, time_s(v, "at", -unix_offset_s())});
    });
}

void save_room(Hotel&, const RoomSaving& e) {
    const Room& r = e.room;
    cJSON* o = e.record;
    add(o, "owner_id", r.owner_id);
    add(o, "owner_name", r.owner_name);
    add(o, "name", r.name);
    add(o, "description", r.description);
    add(o, "model", r.model);
    add(o, "state", int32_t(r.state));
    add(o, "password", r.password);
    add(o, "users_max", r.users_max);
    add(o, "category", r.category);
    add(o, "trade_mode", r.trade_mode);
    add(o, "score", r.score);
    cJSON* tags = cJSON_CreateArray();
    for (const std::string& t : r.tags) cJSON_AddItemToArray(tags, cJSON_CreateString(t.c_str()));
    cJSON_AddItemToObject(o, "tags", tags);
    add(o, "paper_floor", r.paper_floor);
    add(o, "paper_wall", r.paper_wall);
    add(o, "paper_landscape", r.paper_landscape);
    add(o, "moodlight", r.moodlight);
    add(o, "wall_thickness", r.wall_thickness);
    add(o, "floor_thickness", r.floor_thickness);
    add(o, "wall_height", r.wall_height);
    add_bool(o, "hide_wall", r.hide_wall);
    add_bool(o, "allow_pets", r.allow_pets);
    add_bool(o, "allow_pets_eat", r.allow_pets_eat);
    add_bool(o, "allow_walkthrough", r.allow_walkthrough);
    add_bool(o, "staff_pick", r.staff_pick);
    add_bool(o, "move_diagonally", r.move_diagonally);
    add_bool(o, "hide_wired", r.hide_wired);
    add(o, "roller_speed", r.roller_speed);
    cJSON* words = cJSON_CreateArray();
    for (const std::string& w : r.word_filter) cJSON_AddItemToArray(words, cJSON_CreateString(w.c_str()));
    cJSON_AddItemToObject(o, "word_filter", words);
    add(o, "mute_option", r.mute_option);
    add(o, "kick_option", r.kick_option);
    add(o, "ban_option", r.ban_option);
    add(o, "chat_mode", r.chat_mode);
    add(o, "chat_weight", r.chat_weight);
    add(o, "chat_speed", r.chat_speed);
    add(o, "chat_distance", r.chat_distance);
    add(o, "chat_protection", r.chat_protection);
    add_ids(o, "rights", r.rights);
    add_objects(o, "bans", r.bans, [](cJSON* x, const Room::Ban& b) {
        add(x, "user_id", b.user_id);
        add(x, "username", b.username);
        add_time(x, "end", b.end_s);
    });
    add_objects(o, "items", r.items, [](cJSON* x, const RoomItem& i) {
        add(x, "id", i.id);
        add(x, "owner", i.owner_id);
        add(x, "definition", i.definition_id);
        if (i.wall_position.empty()) {
            add(x, "x", i.x);
            add(x, "y", i.y);
            cJSON_AddNumberToObject(x, "z", i.z);
            add(x, "rotation", i.rotation);
        } else {
            add(x, "wall", i.wall_position);
        }
        add(x, "extradata", i.extradata);
        if (i.limited()) {
            add(x, "limited_number", i.limited_number);
            add(x, "limited_stack", i.limited_stack);
        }
    });
}

void load_room(Hotel&, const RoomLoading& e) {
    Room& r = e.room;
    const cJSON* o = e.record;
    r.owner_id = int32(o, "owner_id", r.owner_id);
    r.owner_name = string(o, "owner_name", r.owner_name);
    r.name = string(o, "name", r.name);
    r.description = string(o, "description", r.description);
    r.model = string(o, "model", r.model);
    const int32_t state = int32(o, "state", int32_t(r.state));
    if (state >= int32_t(RoomState::Open) && state <= int32_t(RoomState::Invisible)) r.state = RoomState(state);
    r.password = string(o, "password", r.password);
    r.users_max = int32(o, "users_max", r.users_max);
    r.category = int32(o, "category", r.category);
    r.trade_mode = int32(o, "trade_mode", r.trade_mode);
    r.score = int32(o, "score", r.score);
    r.tags.clear();
    if (const cJSON* tags = item(o, "tags"); cJSON_IsArray(tags)) {
        const cJSON* t = nullptr;
        cJSON_ArrayForEach(t, tags) if (cJSON_IsString(t)) r.tags.emplace_back(t->valuestring);
    }
    r.paper_floor = string(o, "paper_floor", r.paper_floor);
    r.paper_wall = string(o, "paper_wall", r.paper_wall);
    r.paper_landscape = string(o, "paper_landscape", r.paper_landscape);
    r.moodlight = string(o, "moodlight", r.moodlight);
    r.wall_thickness = int32(o, "wall_thickness", r.wall_thickness);
    r.floor_thickness = int32(o, "floor_thickness", r.floor_thickness);
    r.wall_height = int32(o, "wall_height", r.wall_height);
    r.hide_wall = boolean(o, "hide_wall", r.hide_wall);
    r.allow_pets = boolean(o, "allow_pets", r.allow_pets);
    r.allow_pets_eat = boolean(o, "allow_pets_eat", r.allow_pets_eat);
    r.allow_walkthrough = boolean(o, "allow_walkthrough", r.allow_walkthrough);
    r.staff_pick = boolean(o, "staff_pick", r.staff_pick);
    r.move_diagonally = boolean(o, "move_diagonally", r.move_diagonally);
    r.hide_wired = boolean(o, "hide_wired", r.hide_wired);
    r.roller_speed = int32(o, "roller_speed", r.roller_speed);
    r.word_filter.clear();
    if (const cJSON* words = item(o, "word_filter"); cJSON_IsArray(words)) {
        const cJSON* w = nullptr;
        cJSON_ArrayForEach(w, words) if (cJSON_IsString(w) && r.word_filter.size() < Room::MAX_FILTER_WORDS &&
                                         std::ranges::find(r.word_filter, w->valuestring) == r.word_filter.end())
            r.word_filter.emplace_back(w->valuestring);
    }
    r.mute_option = int32(o, "mute_option", r.mute_option);
    r.kick_option = int32(o, "kick_option", r.kick_option);
    r.ban_option = int32(o, "ban_option", r.ban_option);
    r.chat_mode = int32(o, "chat_mode", r.chat_mode);
    r.chat_weight = int32(o, "chat_weight", r.chat_weight);
    r.chat_speed = int32(o, "chat_speed", r.chat_speed);
    r.chat_distance = int32(o, "chat_distance", r.chat_distance);
    r.chat_protection = int32(o, "chat_protection", r.chat_protection);
    r.rights.clear();
    each_id(o, "rights", [&r](int32_t id) {
        if (std::ranges::find(r.rights, id) == r.rights.end()) r.rights.push_back(id);
    });
    r.bans.clear();
    each_object(o, "bans", [&r](const cJSON* b) {
        const int32_t user_id = int32(b, "user_id", 0);
        if (user_id > 0) r.bans.push_back({user_id, string(b, "username", ""), time_s(b, "end", -unix_offset_s())});
    });
    r.items.clear();
    each_object(o, "items", [&r](const cJSON* i) {
        RoomItem it{.id = int32(i, "id", 0), .owner_id = int32(i, "owner", 0), .definition_id = int32(i, "definition", 0),
                    .x = int32(i, "x", 0), .y = int32(i, "y", 0), .z = real(i, "z", 0), .rotation = int32(i, "rotation", 0),
                    .wall_position = string(i, "wall", ""), .extradata = string(i, "extradata", "0"),
                    .limited_number = int32(i, "limited_number", 0), .limited_stack = int32(i, "limited_stack", 0)};
        if (it.id <= 0 || it.id == INT32_MAX || it.definition_id <= 0 || r.items.size() >= core::MAX_ROOM_ITEMS ||
            std::ranges::find(r.items, it.id, &RoomItem::id) != r.items.end())
            return;
        if (it.extradata.empty()) it.extradata = "0";
        if (it.extradata.size() > inventory::ItemsComponent::MAX_EXTRADATA) it.extradata.resize(inventory::ItemsComponent::MAX_EXTRADATA);
        if (it.wall_position.size() > MAX_WALL_POSITION) it.wall_position.resize(MAX_WALL_POSITION);
        inventory::ItemsComponent::reserve_id(it.id);
        r.items.push_back(std::move(it));
    });
}

}  // namespace

void listen_rooms_record(Hotel& h) {
    h.events.listen<UserSaving>(save_visits);
    h.events.listen<UserLoading>(load_visits);
    h.rooms.events.listen<RoomSaving>(save_room);
    h.rooms.events.listen<RoomLoading>(load_room);
}

}  // namespace hotel
