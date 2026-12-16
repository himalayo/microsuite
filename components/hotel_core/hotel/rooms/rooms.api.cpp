// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/rooms/rooms.proto: change the .proto, not this.

#include "hotel/rooms/rooms.api.hpp"

namespace hotel::api::rooms {

void to_pb(const Done& m, hotel_rooms_Done& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Done from_pb(const hotel_rooms_Done& p) {
    (void)p;
    Done m;
    return m;
}

void to_pb(const GetRoom& m, hotel_rooms_GetRoom& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
}

GetRoom from_pb(const hotel_rooms_GetRoom& p) {
    GetRoom m;
    m.room_id = p.room_id;
    return m;
}

void to_pb(const Room& m, hotel_rooms_Room& p, Arena& arena) {
    (void)arena;
    p.id = m.id;
    p.owner_id = m.owner_id;
    p.loaded = m.loaded;
    p.group_id = m.group_id;
    p.user_count = m.user_count;
    p.move_diagonally = m.move_diagonally;
    p.hide_wired = m.hide_wired;
    p.roller_speed = m.roller_speed;
    p.allow_bots_walk = m.allow_bots_walk;
    p.name = pb::str(m.name);
    p.users_max = m.users_max;
    p.muted = m.muted;
    p.door_x = m.door_x;
    p.door_y = m.door_y;
}

Room from_pb(const hotel_rooms_Room& p) {
    Room m;
    m.id = p.id;
    m.owner_id = p.owner_id;
    m.loaded = p.loaded;
    m.group_id = p.group_id;
    m.user_count = p.user_count;
    m.move_diagonally = p.move_diagonally;
    m.hide_wired = p.hide_wired;
    m.roller_speed = p.roller_speed;
    m.allow_bots_walk = p.allow_bots_walk;
    m.name = pb::str(p.name);
    m.users_max = p.users_max;
    m.muted = p.muted;
    m.door_x = p.door_x;
    m.door_y = p.door_y;
    return m;
}

void to_pb(const SetRoom& m, hotel_rooms_SetRoom& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
    if (m.move_diagonally) {
        p.has_move_diagonally = true;
        p.move_diagonally = *m.move_diagonally;
    }
    if (m.hide_wired) {
        p.has_hide_wired = true;
        p.hide_wired = *m.hide_wired;
    }
    if (m.roller_speed) {
        p.has_roller_speed = true;
        p.roller_speed = *m.roller_speed;
    }
    if (m.allow_bots_walk) {
        p.has_allow_bots_walk = true;
        p.allow_bots_walk = *m.allow_bots_walk;
    }
    if (m.users_max) {
        p.has_users_max = true;
        p.users_max = *m.users_max;
    }
    if (m.muted) {
        p.has_muted = true;
        p.muted = *m.muted;
    }
}

SetRoom from_pb(const hotel_rooms_SetRoom& p) {
    SetRoom m;
    m.room_id = p.room_id;
    if (p.has_move_diagonally) m.move_diagonally = p.move_diagonally;
    if (p.has_hide_wired) m.hide_wired = p.hide_wired;
    if (p.has_roller_speed) m.roller_speed = p.roller_speed;
    if (p.has_allow_bots_walk) m.allow_bots_walk = p.allow_bots_walk;
    if (p.has_users_max) m.users_max = p.users_max;
    if (p.has_muted) m.muted = p.muted;
    return m;
}

void to_pb(const GetRights& m, hotel_rooms_GetRights& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
    p.user_id = m.user_id;
}

GetRights from_pb(const hotel_rooms_GetRights& p) {
    GetRights m;
    m.room_id = p.room_id;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const Rights& m, hotel_rooms_Rights& p, Arena& arena) {
    (void)arena;
    p.owner = m.owner;
    p.rights = m.rights;
    p.group_rights = m.group_rights;
}

Rights from_pb(const hotel_rooms_Rights& p) {
    Rights m;
    m.owner = p.owner;
    m.rights = p.rights;
    m.group_rights = p.group_rights;
    return m;
}

void to_pb(const CountActive& m, hotel_rooms_CountActive& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

CountActive from_pb(const hotel_rooms_CountActive& p) {
    (void)p;
    CountActive m;
    return m;
}

void to_pb(const Count& m, hotel_rooms_Count& p, Arena& arena) {
    (void)arena;
    p.count = m.count;
}

Count from_pb(const hotel_rooms_Count& p) {
    Count m;
    m.count = p.count;
    return m;
}

void to_pb(const GetUnit& m, hotel_rooms_GetUnit& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

GetUnit from_pb(const hotel_rooms_GetUnit& p) {
    GetUnit m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const Unit& m, hotel_rooms_Unit& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
    p.unit_id = m.unit_id;
    p.x = m.x;
    p.y = m.y;
    p.z = m.z;
    p.head_rotation = m.head_rotation;
    p.body_rotation = m.body_rotation;
    p.sitting = m.sitting;
    p.sit_height = m.sit_height;
    p.riding = m.riding;
    p.can_force_posture = m.can_force_posture;
    p.user_id = m.user_id;
    p.effect = m.effect;
    p.can_walk = m.can_walk;
    p.fast_walk = m.fast_walk;
    p.teleport = m.teleport;
    p.invisible = m.invisible;
}

Unit from_pb(const hotel_rooms_Unit& p) {
    Unit m;
    m.room_id = p.room_id;
    m.unit_id = p.unit_id;
    m.x = p.x;
    m.y = p.y;
    m.z = p.z;
    m.head_rotation = p.head_rotation;
    m.body_rotation = p.body_rotation;
    m.sitting = p.sitting;
    m.sit_height = p.sit_height;
    m.riding = p.riding;
    m.can_force_posture = p.can_force_posture;
    m.user_id = p.user_id;
    m.effect = p.effect;
    m.can_walk = p.can_walk;
    m.fast_walk = p.fast_walk;
    m.teleport = p.teleport;
    m.invisible = p.invisible;
    return m;
}

void to_pb(const RefreshStatus& m, hotel_rooms_RefreshStatus& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

RefreshStatus from_pb(const hotel_rooms_RefreshStatus& p) {
    RefreshStatus m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const Sit& m, hotel_rooms_Sit& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

Sit from_pb(const hotel_rooms_Sit& p) {
    Sit m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const Stand& m, hotel_rooms_Stand& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

Stand from_pb(const hotel_rooms_Stand& p) {
    Stand m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const Lie& m, hotel_rooms_Lie& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

Lie from_pb(const hotel_rooms_Lie& p) {
    Lie m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const SetBodyRotation& m, hotel_rooms_SetBodyRotation& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.rotation = m.rotation;
}

SetBodyRotation from_pb(const hotel_rooms_SetBodyRotation& p) {
    SetBodyRotation m;
    m.user_id = p.user_id;
    m.rotation = p.rotation;
    return m;
}

void to_pb(const GiveEffect& m, hotel_rooms_GiveEffect& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.effect = m.effect;
    if (m.seconds) {
        p.has_seconds = true;
        p.seconds = *m.seconds;
    }
}

GiveEffect from_pb(const hotel_rooms_GiveEffect& p) {
    GiveEffect m;
    m.user_id = p.user_id;
    m.effect = p.effect;
    if (p.has_seconds) m.seconds = p.seconds;
    return m;
}

void to_pb(const GiveHandItem& m, hotel_rooms_GiveHandItem& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.item = m.item;
}

GiveHandItem from_pb(const hotel_rooms_GiveHandItem& p) {
    GiveHandItem m;
    m.user_id = p.user_id;
    m.item = p.item;
    return m;
}

void to_pb(const Typing& m, hotel_rooms_Typing& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.typing = m.typing;
}

Typing from_pb(const hotel_rooms_Typing& p) {
    Typing m;
    m.user_id = p.user_id;
    m.typing = p.typing;
    return m;
}

void to_pb(const GetTile& m, hotel_rooms_GetTile& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
    p.x = m.x;
    p.y = m.y;
}

GetTile from_pb(const hotel_rooms_GetTile& p) {
    GetTile m;
    m.room_id = p.room_id;
    m.x = p.x;
    m.y = p.y;
    return m;
}

void to_pb(const Tile& m, hotel_rooms_Tile& p, Arena& arena) {
    (void)arena;
    p.exists = m.exists;
    p.state = hotel_rooms_TileState(m.state);
    p.height = m.height;
    p.relative_height = m.relative_height;
    p.stack_height = m.stack_height;
}

Tile from_pb(const hotel_rooms_Tile& p) {
    Tile m;
    m.exists = p.exists;
    m.state = TileState(p.state);
    m.height = p.height;
    m.relative_height = p.relative_height;
    m.stack_height = p.stack_height;
    return m;
}

void to_pb(const GetItems& m, hotel_rooms_GetItems& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
}

GetItems from_pb(const hotel_rooms_GetItems& p) {
    GetItems m;
    m.room_id = p.room_id;
    return m;
}

void to_pb(const Item& m, hotel_rooms_Item& p, Arena& arena) {
    (void)arena;
    p.id = m.id;
    p.owner_id = m.owner_id;
    p.interaction = pb::str(m.interaction);
    p.wall = m.wall;
}

Item from_pb(const hotel_rooms_Item& p) {
    Item m;
    m.id = p.id;
    m.owner_id = p.owner_id;
    m.interaction = pb::str(p.interaction);
    m.wall = p.wall;
    return m;
}

void to_pb(const Items& m, hotel_rooms_Items& p, Arena& arena) {
    p.items_count = pb_size_t(m.items.size());
    p.items = arena.array<hotel_rooms_Item>(m.items.size());
    for (size_t i = 0; i < m.items.size(); i++)
        to_pb(m.items[i], p.items[i], arena);
}

Items from_pb(const hotel_rooms_Items& p) {
    Items m;
    m.items.reserve(p.items_count);
    for (pb_size_t i = 0; i < p.items_count; i++) m.items.push_back(from_pb(p.items[i]));
    return m;
}

void to_pb(const GetUnits& m, hotel_rooms_GetUnits& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
}

GetUnits from_pb(const hotel_rooms_GetUnits& p) {
    GetUnits m;
    m.room_id = p.room_id;
    return m;
}

void to_pb(const Units& m, hotel_rooms_Units& p, Arena& arena) {
    p.units_count = pb_size_t(m.units.size());
    p.units = arena.array<hotel_rooms_Unit>(m.units.size());
    for (size_t i = 0; i < m.units.size(); i++)
        to_pb(m.units[i], p.units[i], arena);
}

Units from_pb(const hotel_rooms_Units& p) {
    Units m;
    m.units.reserve(p.units_count);
    for (pb_size_t i = 0; i < p.units_count; i++) m.units.push_back(from_pb(p.units[i]));
    return m;
}

void to_pb(const Kick& m, hotel_rooms_Kick& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.not_told = m.not_told;
}

Kick from_pb(const hotel_rooms_Kick& p) {
    Kick m;
    m.user_id = p.user_id;
    m.not_told = p.not_told;
    return m;
}

void to_pb(const Forward& m, hotel_rooms_Forward& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.room_id = m.room_id;
}

Forward from_pb(const hotel_rooms_Forward& p) {
    Forward m;
    m.user_id = p.user_id;
    m.room_id = p.room_id;
    return m;
}

void to_pb(const RoomAlert& m, hotel_rooms_RoomAlert& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
    p.text = pb::str(m.text);
    p.style = hotel_rooms_RoomAlert_Style(m.style);
}

RoomAlert from_pb(const hotel_rooms_RoomAlert& p) {
    RoomAlert m;
    m.room_id = p.room_id;
    m.text = pb::str(p.text);
    m.style = RoomAlert::Style(p.style);
    return m;
}

void to_pb(const Dance& m, hotel_rooms_Dance& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.dance = m.dance;
}

Dance from_pb(const hotel_rooms_Dance& p) {
    Dance m;
    m.user_id = p.user_id;
    m.dance = p.dance;
    return m;
}

void to_pb(const SetUnit& m, hotel_rooms_SetUnit& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    if (m.can_walk) {
        p.has_can_walk = true;
        p.can_walk = *m.can_walk;
    }
    if (m.fast_walk) {
        p.has_fast_walk = true;
        p.fast_walk = *m.fast_walk;
    }
    if (m.teleport) {
        p.has_teleport = true;
        p.teleport = *m.teleport;
    }
    if (m.invisible) {
        p.has_invisible = true;
        p.invisible = *m.invisible;
    }
}

SetUnit from_pb(const hotel_rooms_SetUnit& p) {
    SetUnit m;
    m.user_id = p.user_id;
    if (p.has_can_walk) m.can_walk = p.can_walk;
    if (p.has_fast_walk) m.fast_walk = p.fast_walk;
    if (p.has_teleport) m.teleport = p.teleport;
    if (p.has_invisible) m.invisible = p.invisible;
    return m;
}

void to_pb(const Say& m, hotel_rooms_Say& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.text = pb::str(m.text);
    p.bubble = m.bubble;
    p.shout = m.shout;
}

Say from_pb(const hotel_rooms_Say& p) {
    Say m;
    m.user_id = p.user_id;
    m.text = pb::str(p.text);
    m.bubble = p.bubble;
    m.shout = p.shout;
    return m;
}

void to_pb(const WalkTo& m, hotel_rooms_WalkTo& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.x = m.x;
    p.y = m.y;
}

WalkTo from_pb(const hotel_rooms_WalkTo& p) {
    WalkTo m;
    m.user_id = p.user_id;
    m.x = p.x;
    m.y = p.y;
    return m;
}

void to_pb(const PickUp& m, hotel_rooms_PickUp& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
    p.item_id = m.item_id;
}

PickUp from_pb(const hotel_rooms_PickUp& p) {
    PickUp m;
    m.room_id = p.room_id;
    m.item_id = p.item_id;
    return m;
}

void to_pb(const Reload& m, hotel_rooms_Reload& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
}

Reload from_pb(const hotel_rooms_Reload& p) {
    Reload m;
    m.room_id = p.room_id;
    return m;
}

void to_pb(const Intercept& m, hotel_rooms_Intercept& p, Arena& arena) {
    (void)arena;
    p.prefix = pb::str(m.prefix);
}

Intercept from_pb(const hotel_rooms_Intercept& p) {
    Intercept m;
    m.prefix = pb::str(p.prefix);
    return m;
}

void to_pb(const Intercepted& m, hotel_rooms_Intercepted& p, Arena& arena) {
    (void)arena;
    p.line_id = m.line_id;
    p.user_id = m.user_id;
    p.room_id = m.room_id;
    p.unit_id = m.unit_id;
    p.text = pb::str(m.text);
}

Intercepted from_pb(const hotel_rooms_Intercepted& p) {
    Intercepted m;
    m.line_id = p.line_id;
    m.user_id = p.user_id;
    m.room_id = p.room_id;
    m.unit_id = p.unit_id;
    m.text = pb::str(p.text);
    return m;
}

void to_pb(const Verdict& m, hotel_rooms_Verdict& p, Arena& arena) {
    (void)arena;
    p.line_id = m.line_id;
    p.taken = m.taken;
}

Verdict from_pb(const hotel_rooms_Verdict& p) {
    Verdict m;
    m.line_id = p.line_id;
    m.taken = p.taken;
    return m;
}

void to_pb(const Whisper& m, hotel_rooms_Whisper& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.text = pb::str(m.text);
    if (m.bubble) {
        p.has_bubble = true;
        p.bubble = *m.bubble;
    }
}

Whisper from_pb(const hotel_rooms_Whisper& p) {
    Whisper m;
    m.user_id = p.user_id;
    m.text = pb::str(p.text);
    if (p.has_bubble) m.bubble = p.bubble;
    return m;
}

bool Api::get_room(const GetRoom& request, Then<Room> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_get_room_tag;
    to_pb(request, r.module.rooms.call.get_room, arena);
    return pb::call<Room>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Room> {
        if (a.which_module != hotel_api_Answer_rooms_tag || a.module.rooms.which_result != hotel_rooms_Answer_room_tag)
            return std::nullopt;
        return from_pb(a.module.rooms.result.room);
    });
}

bool Api::set_room(const SetRoom& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_set_room_tag;
    to_pb(request, r.module.rooms.call.set_room, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::get_rights(const GetRights& request, Then<Rights> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_get_rights_tag;
    to_pb(request, r.module.rooms.call.get_rights, arena);
    return pb::call<Rights>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Rights> {
        if (a.which_module != hotel_api_Answer_rooms_tag || a.module.rooms.which_result != hotel_rooms_Answer_rights_tag)
            return std::nullopt;
        return from_pb(a.module.rooms.result.rights);
    });
}

bool Api::get_unit(const GetUnit& request, Then<Unit> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_get_unit_tag;
    to_pb(request, r.module.rooms.call.get_unit, arena);
    return pb::call<Unit>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Unit> {
        if (a.which_module != hotel_api_Answer_rooms_tag || a.module.rooms.which_result != hotel_rooms_Answer_unit_tag)
            return std::nullopt;
        return from_pb(a.module.rooms.result.unit);
    });
}

bool Api::get_tile(const GetTile& request, Then<Tile> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_get_tile_tag;
    to_pb(request, r.module.rooms.call.get_tile, arena);
    return pb::call<Tile>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Tile> {
        if (a.which_module != hotel_api_Answer_rooms_tag || a.module.rooms.which_result != hotel_rooms_Answer_tile_tag)
            return std::nullopt;
        return from_pb(a.module.rooms.result.tile);
    });
}

bool Api::get_items(const GetItems& request, Then<Items> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_get_items_tag;
    to_pb(request, r.module.rooms.call.get_items, arena);
    return pb::call<Items>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Items> {
        if (a.which_module != hotel_api_Answer_rooms_tag || a.module.rooms.which_result != hotel_rooms_Answer_items_tag)
            return std::nullopt;
        return from_pb(a.module.rooms.result.items);
    });
}

bool Api::count_active(const CountActive& request, Then<Count> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_count_active_tag;
    to_pb(request, r.module.rooms.call.count_active, arena);
    return pb::call<Count>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Count> {
        if (a.which_module != hotel_api_Answer_rooms_tag || a.module.rooms.which_result != hotel_rooms_Answer_count_tag)
            return std::nullopt;
        return from_pb(a.module.rooms.result.count);
    });
}

bool Api::intercept(const Intercept& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_intercept_tag;
    to_pb(request, r.module.rooms.call.intercept, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::verdict(const Verdict& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_verdict_tag;
    to_pb(request, r.module.rooms.call.verdict, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::whisper(const Whisper& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_whisper_tag;
    to_pb(request, r.module.rooms.call.whisper, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::typing(const Typing& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_typing_tag;
    to_pb(request, r.module.rooms.call.typing, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::refresh_status(const RefreshStatus& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_refresh_status_tag;
    to_pb(request, r.module.rooms.call.refresh_status, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::sit(const Sit& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_sit_tag;
    to_pb(request, r.module.rooms.call.sit, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::stand(const Stand& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_stand_tag;
    to_pb(request, r.module.rooms.call.stand, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::lie(const Lie& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_lie_tag;
    to_pb(request, r.module.rooms.call.lie, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::set_body_rotation(const SetBodyRotation& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_set_body_rotation_tag;
    to_pb(request, r.module.rooms.call.set_body_rotation, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::give_effect(const GiveEffect& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_give_effect_tag;
    to_pb(request, r.module.rooms.call.give_effect, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::give_hand_item(const GiveHandItem& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_give_hand_item_tag;
    to_pb(request, r.module.rooms.call.give_hand_item, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::pick_up(const PickUp& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_pick_up_tag;
    to_pb(request, r.module.rooms.call.pick_up, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::reload(const Reload& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_reload_tag;
    to_pb(request, r.module.rooms.call.reload, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::get_units(const GetUnits& request, Then<Units> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_get_units_tag;
    to_pb(request, r.module.rooms.call.get_units, arena);
    return pb::call<Units>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Units> {
        if (a.which_module != hotel_api_Answer_rooms_tag || a.module.rooms.which_result != hotel_rooms_Answer_units_tag)
            return std::nullopt;
        return from_pb(a.module.rooms.result.units);
    });
}

bool Api::kick(const Kick& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_kick_tag;
    to_pb(request, r.module.rooms.call.kick, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::forward(const Forward& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_forward_tag;
    to_pb(request, r.module.rooms.call.forward, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::room_alert(const RoomAlert& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_room_alert_tag;
    to_pb(request, r.module.rooms.call.room_alert, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::dance(const Dance& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_dance_tag;
    to_pb(request, r.module.rooms.call.dance, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::set_unit(const SetUnit& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_set_unit_tag;
    to_pb(request, r.module.rooms.call.set_unit, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::say(const Say& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_say_tag;
    to_pb(request, r.module.rooms.call.say, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::walk_to(const WalkTo& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_walk_to_tag;
    to_pb(request, r.module.rooms.call.walk_to, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

void Api::dispatch(const hotel_rooms_Event& event) const {
    switch (event.which_event) {
        case hotel_rooms_Event_intercepted_tag:
            if (on_intercepted_) on_intercepted_(from_pb(event.event.intercepted));
            return;
        default: return;
    }
}

namespace {
hotel_api_Event event_of(const Intercepted& event, Arena& arena) {
    hotel_api_Event e = hotel_api_Event_init_zero;
    e.which_module = hotel_api_Event_rooms_tag;
    e.module.rooms.which_event = hotel_rooms_Event_intercepted_tag;
    to_pb(event, e.module.rooms.event.intercepted, arena);
    return e;
}
}  // namespace

void publish(::hotel::api::Api& api, const Intercepted& event) {
    Arena arena;
    api.publish(event_of(event, arena));
}

void send(::hotel::api::Api& api, ClientId to, const Intercepted& event) {
    Arena arena;
    api.send(to, event_of(event, arena));
}

}  // namespace hotel::api::rooms

namespace hotel::rooms_api {

namespace {

void put_room(const ::hotel::api::rooms::Room& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_rooms_tag;
    a.module.rooms.which_result = hotel_rooms_Answer_room_tag;
    to_pb(value, a.module.rooms.result.room, arena);
}

void put_rights(const ::hotel::api::rooms::Rights& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_rooms_tag;
    a.module.rooms.which_result = hotel_rooms_Answer_rights_tag;
    to_pb(value, a.module.rooms.result.rights, arena);
}

void put_unit(const ::hotel::api::rooms::Unit& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_rooms_tag;
    a.module.rooms.which_result = hotel_rooms_Answer_unit_tag;
    to_pb(value, a.module.rooms.result.unit, arena);
}

void put_tile(const ::hotel::api::rooms::Tile& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_rooms_tag;
    a.module.rooms.which_result = hotel_rooms_Answer_tile_tag;
    to_pb(value, a.module.rooms.result.tile, arena);
}

void put_items(const ::hotel::api::rooms::Items& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_rooms_tag;
    a.module.rooms.which_result = hotel_rooms_Answer_items_tag;
    to_pb(value, a.module.rooms.result.items, arena);
}

void put_count(const ::hotel::api::rooms::Count& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_rooms_tag;
    a.module.rooms.which_result = hotel_rooms_Answer_count_tag;
    to_pb(value, a.module.rooms.result.count, arena);
}

void put_units(const ::hotel::api::rooms::Units& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_rooms_tag;
    a.module.rooms.which_result = hotel_rooms_Answer_units_tag;
    to_pb(value, a.module.rooms.result.units, arena);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_rooms_Request& request) {
    switch (request.which_call) {
        case hotel_rooms_Request_get_room_tag:
            return get_room(h, ::hotel::api::rooms::from_pb(request.call.get_room), api::Answer<::hotel::api::rooms::Room>(reply, put_room));
        case hotel_rooms_Request_set_room_tag:
            return set_room(h, ::hotel::api::rooms::from_pb(request.call.set_room), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_get_rights_tag:
            return get_rights(h, ::hotel::api::rooms::from_pb(request.call.get_rights), api::Answer<::hotel::api::rooms::Rights>(reply, put_rights));
        case hotel_rooms_Request_get_unit_tag:
            return get_unit(h, ::hotel::api::rooms::from_pb(request.call.get_unit), api::Answer<::hotel::api::rooms::Unit>(reply, put_unit));
        case hotel_rooms_Request_get_tile_tag:
            return get_tile(h, ::hotel::api::rooms::from_pb(request.call.get_tile), api::Answer<::hotel::api::rooms::Tile>(reply, put_tile));
        case hotel_rooms_Request_get_items_tag:
            return get_items(h, ::hotel::api::rooms::from_pb(request.call.get_items), api::Answer<::hotel::api::rooms::Items>(reply, put_items));
        case hotel_rooms_Request_count_active_tag:
            return count_active(h, ::hotel::api::rooms::from_pb(request.call.count_active), api::Answer<::hotel::api::rooms::Count>(reply, put_count));
        case hotel_rooms_Request_intercept_tag:
            return intercept(h, ::hotel::api::rooms::from_pb(request.call.intercept), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_verdict_tag:
            return verdict(h, ::hotel::api::rooms::from_pb(request.call.verdict), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_whisper_tag:
            return whisper(h, ::hotel::api::rooms::from_pb(request.call.whisper), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_typing_tag:
            return typing(h, ::hotel::api::rooms::from_pb(request.call.typing), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_refresh_status_tag:
            return refresh_status(h, ::hotel::api::rooms::from_pb(request.call.refresh_status), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_sit_tag:
            return sit(h, ::hotel::api::rooms::from_pb(request.call.sit), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_stand_tag:
            return stand(h, ::hotel::api::rooms::from_pb(request.call.stand), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_lie_tag:
            return lie(h, ::hotel::api::rooms::from_pb(request.call.lie), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_set_body_rotation_tag:
            return set_body_rotation(h, ::hotel::api::rooms::from_pb(request.call.set_body_rotation), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_give_effect_tag:
            return give_effect(h, ::hotel::api::rooms::from_pb(request.call.give_effect), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_give_hand_item_tag:
            return give_hand_item(h, ::hotel::api::rooms::from_pb(request.call.give_hand_item), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_pick_up_tag:
            return pick_up(h, ::hotel::api::rooms::from_pb(request.call.pick_up), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_reload_tag:
            return reload(h, ::hotel::api::rooms::from_pb(request.call.reload), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_get_units_tag:
            return get_units(h, ::hotel::api::rooms::from_pb(request.call.get_units), api::Answer<::hotel::api::rooms::Units>(reply, put_units));
        case hotel_rooms_Request_kick_tag:
            return kick(h, ::hotel::api::rooms::from_pb(request.call.kick), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_forward_tag:
            return forward(h, ::hotel::api::rooms::from_pb(request.call.forward), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_room_alert_tag:
            return room_alert(h, ::hotel::api::rooms::from_pb(request.call.room_alert), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_dance_tag:
            return dance(h, ::hotel::api::rooms::from_pb(request.call.dance), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_set_unit_tag:
            return set_unit(h, ::hotel::api::rooms::from_pb(request.call.set_unit), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_say_tag:
            return say(h, ::hotel::api::rooms::from_pb(request.call.say), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        case hotel_rooms_Request_walk_to_tag:
            return walk_to(h, ::hotel::api::rooms::from_pb(request.call.walk_to), api::Answer<::hotel::api::rooms::Done>(reply, nullptr));
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::rooms_api
