#include "hotel/rooms/entry.hpp"

#include <string>
#include <utility>

#include "core/clock.hpp"
#include "core/redis.hpp"
#include "hotel/common/text.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/rights.hpp"
#include "hotel/rooms/settings.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

InRoom in_room(Connection& c) {
    if (!c.authed || !c.user->room) return {};
    RoomUnit* unit = c.user->room->unit_of(*c.user);
    return unit ? InRoom{c.user->room, unit} : InRoom{};
}

bool has_rights(const Room& room, const User& u) {
    if (is_room_owner(room, u) || std::ranges::find(room.rights, u.id) != room.rights.end()) return true;
    // Arcturus's hasRights also counts the level the user's unit was given, while they are in the room.
    for (const RoomUnit& unit : room.units)
        if (unit.user == &u) return unit.rights_level != RIGHTS_NONE;
    return false;
}

void send_room(Room& room, const Composer& p) {
    SharedPacket shared{p};
    for (RoomUnit& unit : room.users())
        if (Connection* c = connection_of(*unit.user)) shared.send(*c);
}

namespace {
const char* TAG = "rooms";


// Drops the room's model when nobody is in it or entering it, to keep memory free; Arcturus keeps a room loaded until its owner goes
// offline (see unload_room), so unit ids go on.
void release_model_if_unused(Hotel& h, Room& room) {
    if (room.has_users() || !room.loading.empty()) return;
    room.model_data.reset();
    unload_room_items(h, room);
}

// Arcturus's Room.dispose: unloaded, its mutes forgotten; the next to enter loads it again, with unit ids from 0.
void unload_room(Hotel& h, Room& room) {
    if (!std::exchange(room.loaded, false)) return;
    room.mutes.clear();
    h.rooms.events.publish(h, RoomDisposed{room});  // its pets' units go (hotel/pets/)
    room.units.erase_if([](const RoomUnit& u) { return !u.is_user(); });
    room.pet_owners_shown.clear();
}

// Out, again, of the room a ban took the user from (User::removed_from): the room is told their unit left. Unless they are entering
// a room (Arcturus's removeHabbo), it is its leaveRoom: VisitorLeft, and on the hotel view the user HotelView.
enum class Again { Entering, HotelView, Leaving };
void leave_removed_room(Hotel& h, User& u, Again how) {
    const UserRoomState::RemovedFrom from = std::exchange(u.room_state.removed_from, {});
    if (from.room_id == 0) return;
    Room* room = h.rooms.find(from.room_id);
    if (!room) return;
    send_room(*room, RoomUserRemoveComposer{from.unit_id});
    if (how == Again::Entering) return;
    if (how == Again::HotelView)
        if (Connection* c = connection_of(u)) send(*c, Composer{packets::out::HOTEL_VIEW});
    h.rooms.events.publish(h, VisitorLeft{*room, u});
}

// Loading the room from now on (RoomState::loading_room), and among its Room::loading; it must be loading none.
void start_loading(User& u, Room& room) {
    u.room_state.loading_room = room.id;
    room.loading.push_back(u.id);
}

// No longer loading the room: the room, still there, or nullptr.
Room* end_loading(Hotel& h, User& u) {
    const int32_t id = std::exchange(u.room_state.loading_room, 0);
    Room* room = id ? h.rooms.find(id) : nullptr;
    if (room) std::erase(room->loading, u.id);
    return room;
}

void stop_loading(Hotel& h, User& u) {
    if (Room* room = end_loading(h, u)) release_model_if_unused(h, *room);
}

// Arcturus's enterRoom check: banned, and not one who may enter any room.
bool banned_from(Room& room, const User& u) {
    return is_banned(room, u, core::now_us() / core::US_PER_S) && u.rank().any_room_owner != Access::Yes &&
           u.rank().enter_any_room != Access::Yes;
}

// Arcturus's logEnter (hotel.room.enter.logs): the room as the user's newest visit.
void log_visit(User& u, const Room& room) {
    std::erase_if(u.room_visits, [&](const User::RoomVisit& v) { return v.room_id == room.id; });
    if (u.room_visits.size() >= User::MAX_ROOM_VISITS) u.room_visits.erase(u.room_visits.begin());
    u.room_visits.push_back({room.id, core::now_us() / core::US_PER_S});
    u.mark_saved();
}

void to_hotel_view(Hotel& h, User& u) {
    stop_loading(h, u);
    send_to(u, Composer{packets::out::HOTEL_VIEW});
}

void enter_room(Hotel& h, User& u, Room& room);  // below

// The room itself: its maps, then the user in it with its units and furniture. Nitro v1 asks for it once the room is ready; WIN63 has
// no such request, and gets it unasked (send_room_open).
void send_room_contents(Hotel& h, User& u, Room& room) {
    send_to(u, RoomRelativeMapComposer{room});
    send_to(u, RoomHeightMapComposer{*room.model_data, room.wall_height});
    enter_room(h, u, room);
}

// The rest of Arcturus's openRoom, once the room has its model. To a WIN63 client, in Habbo's order: RoomReady, the entry tile, the
// room's properties, then the room itself, as turbo-cloud sends it.
void send_room_open(Hotel& h, User& u, Room& room) {
    const Connection* c = connection_of(u);
    const bool win63 = c && c->revision == Revision::Win63;
    send_to(u, RoomIdOnWin63Composer{packets::out::ROOM_OPEN, room.id});
    send_to(u, RoomReadyComposer{room.model_data->name(), room.id});
    if (win63) send_to(u, RoomEntryTileComposer{*room.model_data});
    if (room.paper_wall != "0.0") send_to(u, RoomPaintComposer{"wallpaper", room.paper_wall});
    if (room.paper_floor != "0.0") send_to(u, RoomPaintComposer{"floor", room.paper_floor});
    send_to(u, RoomPaintComposer{"landscape", room.paper_landscape});
    send_rights(h, u, room);
    send_to(u, RoomScoreComposer{room.score, may_vote(room, u)});
    send_to(u, RoomEventComposer{});
    if (win63) send_room_contents(h, u, room);
    // Arcturus progresses RoomEntry here for a room of another's the user has not visited, but with hotel.room.enter.logs on (the
    // base data's setting) its logEnter has already marked the room visited by then, so it never does: neither does this.
}

// Once the room's furniture has its definitions (from Redis, when nobody has them), the rest of openRoom.
void open_with_items(Hotel& h, User& u, Room& room) {
    const UserRef ref = u.ref();
    const int32_t room_id = room.id;
    const bool queued = load_room_items(h, room, [ref, room_id](Hotel& h) {
        User* usr = h.users.find(ref);
        if (!usr || usr->room_state.loading_room != room_id) return;
        Room* r = h.rooms.find(room_id);
        if (!r || !r->model_data) return to_hotel_view(h, *usr);
        send_room_open(h, *usr, *r);
    });
    if (!queued) {
        LOGW(TAG, "Redis queue full: user %ld cannot enter room %ld", long(u.id), long(room_id));
        to_hotel_view(h, u);
    }
}

// Arcturus's openRoom: past the access checks.
void open_room(Hotel& h, User& u, Room& room) {
    log_visit(u, room);
    if (u.room_state.room_queue > 0) {  // let in at the doorbell: no longer waiting there
        if (Room* queued = h.rooms.find(u.room_state.room_queue)) send_room(*queued, HideDoorbellComposer{queued->id, u.username()});
    }
    u.room_state.room_queue = 0;
    send_to(u, HideDoorbellComposer{room.id});
    if (room.user_count() >= room.users_max && u.rank().full_rooms != Access::Yes && !is_room_owner(room, u))
        return send_to(u, RoomEnterErrorComposer{RoomEnterErrorComposer::FULL});
    end_loading(h, u);  // a room they were loading before: no longer
    start_loading(u, room);
    if (!room.model_data) room.model_data = cached_room_model(room.model);
    if (room.model_data) return open_with_items(h, u, room);

    // The room may have gone by the time Redis answers, so it is looked up again, and the user may have given up on it.
    const int32_t room_id = room.id;
    const std::string model = room.model;
    auto loaded = [room_id, model](Hotel& h, User& u, core::redis::Result& res) {
        if (u.room_state.loading_room != room_id) return;
        Room* r = h.rooms.find(room_id);
        if (!r) return to_hotel_view(h, u);
        if (!r->model_data) {
            if (!res.ok) {
                LOGW(TAG, "Redis unavailable: user %ld cannot enter room %ld", long(u.id), long(room_id));
                return to_hotel_view(h, u);
            }
            std::shared_ptr<const RoomModel> m;
            if (res.replies[0].is_bulk()) m = RoomModel::parse(model, res.replies[0].str);
            if (!m) {
                LOGW(TAG, "room %ld: model \"%s\" missing or malformed in Redis", long(room_id), model.c_str());
                return to_hotel_view(h, u);
            }
            cache_room_model(m);
            r->model_data = std::move(m);
        }
        open_with_items(h, u, *r);
    };
    if (!query_for(h, u, {{"HGET", "room_models", model}}, loaded)) {
        LOGW(TAG, "Redis queue full: user %ld cannot enter room %ld", long(u.id), long(room_id));
        to_hotel_view(h, u);
    }
}

// Arcturus's enterRoom(habbo, room): the second step.
void enter_room(Hotel& h, User& u, Room& room) {
    const RoomModel& m = *room.model_data;
    end_loading(h, u);
    const int32_t level = send_rights(h, u, room);
    RoomUnit unit;
    unit.id = room.next_unit_id++;
    unit.user = &u;
    unit.x = unit.prev_x = unit.goal_x = m.door_x();
    unit.y = unit.prev_y = unit.goal_y = m.door_y();
    unit.prev_z = u.room_state.last_unit_z;  // Arcturus's setLocation, before setZ
    unit.z = tile_stack_height(room, m.door_x(), m.door_y());
    unit.head_rotation = unit.body_rotation = m.door_direction();
    unit.rights_level = level;
    unit.status_changed = true;  // as Arcturus's refreshRightsForHabbo: in the next tick's RoomUserStatus too
    room.units.push_back(unit);
    u.room = &room;
    u.set_in_room(true);

    // Everyone, the newcomer included (as Arcturus, whose list already holds them), sees the newcomer; then the newcomer gets
    // everyone.
    // Arcturus builds the newcomer's status once for each of them, and each build moves its previous position to where it is: the
    // first sees where it came from, the rest where it is.
    const std::span<const RoomUnit> one{&room.units.back(), 1};
    for (RoomUnit& other : room.users()) {
        Connection* c = connection_of(*other.user);
        if (!c) continue;
        send(*c, RoomUsersComposer{one});
        send(*c, RoomUserStatusComposer{one});
        status_sent(room.units.back());
    }
    send_to(u, RoomUsersComposer{room.units});  // their users
    send_to(u, RoomUserStatusComposer{room.units, RoomUserStatusComposer::USERS});
    for (RoomUnit& x : room.users()) status_sent(x);
    h.rooms.events.publish(h, UnitEntered{room, room.units.back()});  // what the unit wears (hotel/rooms/listeners.hpp)
    h.rooms.events.publish(h, UsersShown{room, u});  // its bots (hotel/bots/)
    send_to(u, RoomPaneComposer{room.id, is_room_owner(room, u)});
    send_to(u, RoomThicknessComposer{room});
    send_to(u, RoomDataComposer{room, u, false, true});
    send_to(u, RoomWallItemsComposer{room, h.users});
    send_to(u, RoomFloorItemsComposer{room, h.users});
    h.rooms.events.publish(h, FurnitureShown{room});
    h.rooms.events.publish(h, OtherUnitsShowing{room, u});  // its pets (hotel/pets/)
    // What everyone in the room, the newcomer too, is doing: dancing, carrying something, wearing an effect, idle. And who ignores whom, both ways, so
    // each client knows whose chat it will not get.
    for (const RoomUnit& x : room.users()) {
        if (x.dance > 0) send_to(u, RoomUnitValueComposer{packets::out::ROOM_USER_DANCE, x.id, x.dance});
        if (x.hand_item > 0) send_to(u, RoomUnitValueComposer{packets::out::ROOM_USER_HAND_ITEM, x.id, x.hand_item});
        if (x.effect > 0) send_to(u, RoomUserEffectComposer{x.id, x.effect});
        if (is_idle(x)) send_to(u, RoomUnitIdleComposer{x.id, true});
        if (x.user->ignores(u)) send_to(*x.user, IgnoreResultComposer{IgnoreResultComposer::IGNORED, u.username()});
        if (u.ignores(*x.user)) send_to(u, IgnoreResultComposer{IgnoreResultComposer::IGNORED, x.user->username()});
    }
    h.rooms.events.publish(h, RoomEntered{room, u});  // the group badges worn in the room (hotel/groups/), the tour
}

}  // namespace

bool is_room_owner(const Room& room, const User& user) {
    return room.owner_id == user.id || user.rank().any_room_owner == Access::Yes;
}

void leave_room(Hotel& h, User& u, bool hotel_view, bool hosted) {
    stop_loading(h, u);
    if (Room* room = std::exchange(u.room, nullptr)) {
        if (const RoomUnit* unit = room->unit_of(u)) {
            const int32_t id = unit->id;
            u.room_state.last_unit_z = unit->z;
            room->units.erase_if([&u](const RoomUnit& x) { return x.user == &u; });
            send_room(*room, RoomUserRemoveComposer{id});
        }
        u.set_in_room(false);
        if (hosted) h.rooms.events.publish(h, VisitorLeft{*room, u});  // Arcturus's leaveRoom, not its removeHabbo alone
        release_model_if_unused(h, *room);
    }
    if (hotel_view) send_to(u, Composer{packets::out::HOTEL_VIEW});
}

void leave_banned_room(Hotel& h, User& u) { leave_removed_room(h, u, Again::Leaving); }

void rooms_on_user_removing(Hotel& h, const UserRemoving& e) {
    leave_room(h, e.user, false, false);
    e.user.room_state.removed_from = {};
    if (const int32_t queued = std::exchange(e.user.room_state.room_queue, 0))
        if (Room* room = h.rooms.find(queued)) send_room(*room, HideDoorbellComposer{room->id, e.user.username()});
}

void rooms_on_user_renamed(Hotel& h, const UserRenamed& e) {
    User& u = e.user;
    for (Room* r : h.rooms.rooms_of(u.id)) r->owner_name = u.username();
    for (Room& r : h.rooms.all()) {  // renames are rare: the bans are looked for in every room
        bool changed = r.owner_id == u.id;
        for (Room::Ban& b : r.bans)
            if (b.user_id == u.id) b.username = u.username(), changed = true;
        if (changed) h.rooms.changed(r);
    }
    // Arcturus tells the room, or the user when they are in none (with the unit they last had).
    if (u.room) {
        if (const RoomUnit* unit = u.room->unit_of(u)) send_room(*u.room, RoomUserNameChangedComposer{u.id, unit->id, u.username()});
    } else {
        send_to(u, RoomUserNameChangedComposer{u.id, 0, u.username()});
    }
}

void load_rooms_of(Hotel& h, const User& u) {
    for (Room* r : h.rooms.rooms_of(u.id)) r->active = true;
}

void unload_rooms_of(Hotel& h, const User& u) {
    for (Room* r : h.rooms.rooms_of(u.id))
        if (r->user_count() == 0) {
            unload_room(h, *r);
            r->active = false;
        }
}

void clear_inactive_rooms(Hotel& h) {
    for (Room& r : h.rooms.all()) {
        if (!r.active || r.loaded) continue;
        const User* owner = h.users.find_by_id(r.owner_id);
        if (owner && owner->online()) continue;
        if (r.user_count() == 0) r.active = false;
    }
}

void enter_room_past_checks(Hotel& h, User& u, Room& room) {
    if (banned_from(room, u)) return send_to(u, RoomEnterErrorComposer{RoomEnterErrorComposer::BANNED});
    if (u.room_state.room_queue != room.id) send_room(room, HideDoorbellComposer{room.id, u.username()});
    open_room(h, u, room);
}

void eject_all(Hotel& h, Room& room) {
    while (room.has_users()) {
        User& u = *room.users().begin()->user;
        // Never so: a user's unit is in the room they are in. Were it not, leaving would take them out of that other room, not this
        // one, and this would go round for good on the game thread.
        if (u.room != &room) {
            LOGE("rooms", "user %ld has a unit in room %ld, but is not in it: the unit taken out", long(u.id), long(room.id));
            room.units.erase_if([&u](const RoomUnit& x) { return x.user == &u; });
            continue;
        }
        leave_room(h, u, true);
    }
    for (const int32_t id : std::vector<int32_t>(room.loading))  // a copy: each leaves it
        if (User* u = h.users.find_by_id(id)) to_hotel_view(h, *u);
}

bool on_get_guest_room(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t a = r.i32();
    const int32_t b = r.i32();
    if (!r.ok()) return false;
    if (const Room* room = h.rooms.load(id)) send(c, RoomDataComposer{*room, *c.user, true, !(a == 0 && b == 1)});
    return true;
}

bool on_room_enter(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const std::string_view password = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    // As Arcturus: ignored while another room is loading. (Its one-a-second limit compares seconds with milliseconds, so it never
    // applies, and is left out.)
    if (u.room_state.loading_room != 0) return true;
    if (u.room) leave_room(h, u, false, false);  // Arcturus's removeHabbo: not a leaveRoom
    leave_removed_room(h, u, Again::Entering);
    Room* room = h.rooms.load(id);
    if (!room) return true;
    if (!room->loaded) {  // Arcturus's loadData: unit ids from 0, its pets' first
        room->loaded = true;
        room->next_unit_id = 0;
        h.rooms.events.publish(h, RoomStarted{*room});
    }
    if (banned_from(*room, u)) {
        send(c, RoomEnterErrorComposer{RoomEnterErrorComposer::BANNED});
        return true;
    }
    // Arcturus takes the user out of the room's doorbell queue first, unless it is the one they wait at, which tells those in the
    // room whether or not they were in it.
    if (u.room_state.room_queue != room->id) send_room(*room, HideDoorbellComposer{room->id, u.username()});
    if (is_room_owner(*room, u) || room->state == RoomState::Open || u.rank().enter_any_room == Access::Yes || has_rights(*room, u)) {
        open_room(h, u, *room);
    } else if (room->state == RoomState::Locked) {
        // The doorbell rings for everyone in the room with rights; with nobody to answer, the door stays shut.
        bool rang = false;
        for (RoomUnit& unit : room->users())
            if (has_rights(*room, *unit.user)) {
                send_to(*unit.user, DoorbellComposer{u.username()});
                rang = true;
            }
        if (!rang) {
            send(c, RoomAccessDeniedComposer{});
            to_hotel_view(h, u);
            return true;
        }
        u.room_state.room_queue = room->id;
        send(c, DoorbellComposer{""});
    } else if (room->state == RoomState::Password) {
        if (text::iequals(room->password, password)) {
            open_room(h, u, *room);
        } else {
            send(c, GenericErrorComposer{GenericErrorComposer::WRONG_PASSWORD});
            to_hotel_view(h, u);
        }
    } else {  // invisible
        to_hotel_view(h, u);
    }
    return true;
}

bool on_room_entry_data(Hotel& h, Connection& c, Reader&) {
    User& u = *c.user;
    if (u.room_state.loading_room == 0) return true;
    Room* room = h.rooms.find(u.room_state.loading_room);
    if (!room || !room->model_data) return true;  // asked before RoomReady: the model is still on its way
    send_room_contents(h, u, *room);
    return true;
}

// Nitro v1's FurnitureAliases is the header Arcturus takes for the room's heightmap request; WIN63's GetFurnitureAliases, at login,
// is what it says, and its room comes unasked.
bool on_furniture_aliases(Hotel& h, Connection& c, Reader& r) {
    if (c.revision != Revision::Win63) return on_room_entry_data(h, c, r);
    send(c, FurnitureAliasesComposer{});
    return true;
}

bool on_hotel_view(Hotel& h, Connection& c, Reader&) {
    // Arcturus's HotelViewEvent: out of the room, with HotelView, as leaveRoom sends it.
    User& u = *c.user;
    stop_loading(h, u);
    if (u.room) leave_room(h, u, true);
    leave_removed_room(h, u, Again::HotelView);
    // Waiting at a doorbell: no longer. (Arcturus leaves the user's queued room set, so letting them in later would still tell that
    // room; so does this.)
    if (u.room_state.room_queue != 0) {
        if (Room* queued = h.rooms.find(u.room_state.room_queue)) send_room(*queued, HideDoorbellComposer{queued->id, u.username()});
        else u.room_state.room_queue = 0;
        send(c, Composer{packets::out::HOTEL_VIEW});
    }
    return true;
}

}  // namespace hotel
