// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/rooms/rooms.proto: change the .proto, not this.

// The rooms module's API (hotel/rooms): rooms, the units in them, their tiles and furniture, and what is said there. What it does
// is what Arcturus's Room and RoomUnit do for its commands and wired; a unit is a user's, found by the user's id, in the room they
// are in (NOT_FOUND when they are in none).
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/api/typed.hpp"
#include "hotel/rooms/rooms.pb.h"

namespace hotel::api::rooms {

enum class TileState : int32_t {
    OPEN = hotel_rooms_TileState_OPEN,
    BLOCKED = hotel_rooms_TileState_BLOCKED,
    SIT = hotel_rooms_TileState_SIT,
    LAY = hotel_rooms_TileState_LAY,
    INVALID = hotel_rooms_TileState_INVALID,
};

struct Done {};

// A room, by id.
struct GetRoom {
    int32_t room_id = 0;
};

struct Room {
    int32_t id = 0;
    int32_t owner_id = 0;
    bool loaded = false;  // active: someone is in it, or it was loaded since
    int32_t group_id = 0;  // 0: none
    int32_t user_count = 0;
    bool move_diagonally = false;  // units may step diagonally (Arcturus's moveDiagonally)
    bool hide_wired = false;  // its wired is not shown
    int32_t roller_speed = 0;
    bool allow_bots_walk = false;  // its bots may walk on their own (not saved)
    std::string name = {};
    int32_t users_max = 0;
    bool muted = false;  // only those with rights are heard (not saved)
    int32_t door_x = 0;
    int32_t door_y = 0;
};

// What is set changes, and is saved; the rest stays. hide_wired removes the wired from everyone's view, or shows it again.
struct SetRoom {
    int32_t room_id = 0;
    std::optional<bool> move_diagonally = std::nullopt;
    std::optional<bool> hide_wired = std::nullopt;
    std::optional<int32_t> roller_speed = std::nullopt;
    std::optional<bool> allow_bots_walk = std::nullopt;
    std::optional<int32_t> users_max = std::nullopt;
    std::optional<bool> muted = std::nullopt;
};

// What the user may do in the room.
struct GetRights {
    int32_t room_id = 0;
    int32_t user_id = 0;
};

struct Rights {
    bool owner = false;  // the room's owner, or a rank that owns every room
    bool rights = false;  // rights in the room (Arcturus's hasRights)
    int32_t group_rights = 0;  // their level in the room's group: 0 none, 2 rights (a member, where members decorate), 3 admin
};

// How many rooms are loaded.
struct CountActive {};

struct Count {
    int32_t count = 0;
};

struct GetUnit {
    int32_t user_id = 0;
};

struct Unit {
    int32_t room_id = 0;
    int32_t unit_id = 0;
    int32_t x = 0;
    int32_t y = 0;
    double z = 0;
    int32_t head_rotation = 0;
    int32_t body_rotation = 0;
    bool sitting = false;  // on the floor, or on furniture
    double sit_height = 0;  // what it sits at, when sitting
    bool riding = false;  // on a horse
    bool can_force_posture = false;  // may be made to sit or lie where it is (not in water)
    int32_t user_id = 0;
    int32_t effect = 0;  // the effect worn, 0 for none
    bool can_walk = false;  // not frozen
    bool fast_walk = false;  // two tiles a step
    bool teleport = false;  // goes straight to the tile it is sent to
    bool invisible = false;  // nobody sees it
};

// Arcturus's updateHabbo: no longer sitting where there is nothing to sit on, and its status sent to the room.
struct RefreshStatus {
    int32_t user_id = 0;
};

// Arcturus's makeSit: sat on the floor on a straight rotation, unless it already sits or may not here.
struct Sit {
    int32_t user_id = 0;
};

// makeStand: up off the floor or a chair (not off a bed one may sit on), on a straight rotation.
struct Stand {
    int32_t user_id = 0;
};

// Lying where it is (the LAY status), its status sent to the room.
struct Lie {
    int32_t user_id = 0;
};

// Turned, nothing sent: the next status shows it.
struct SetBodyRotation {
    int32_t user_id = 0;
    int32_t rotation = 0;
};

// The effect (0 for none) for that many seconds, or for ever; the room is told.
struct GiveEffect {
    int32_t user_id = 0;
    int32_t effect = 0;
    std::optional<int64_t> seconds = std::nullopt;
};

struct GiveHandItem {
    int32_t user_id = 0;
    int32_t item = 0;
};

// Typing, or not: the room is shown.
struct Typing {
    int32_t user_id = 0;
    bool typing = false;
};

// A tile of the room's map. exists is false off the map, and the rest is unset.
struct GetTile {
    int32_t room_id = 0;
    int32_t x = 0;
    int32_t y = 0;
};

struct Tile {
    bool exists = false;
    TileState state = TileState{};
    int32_t height = 0;  // the map's height there
    int32_t relative_height = 0;  // Arcturus's getRelativeHeight
    double stack_height = 0;  // where something placed would stand
};

// The room's furniture, floor and wall, in the room's order.
struct GetItems {
    int32_t room_id = 0;
};

struct Item {
    int32_t id = 0;
    int32_t owner_id = 0;
    std::string interaction = {};  // its interaction type (items_base.interaction_type), lower case
    bool wall = false;
};

struct Items {
    std::vector<Item> items = {};
};

// The users' units in the room, in the order they came in.
struct GetUnits {
    int32_t room_id = 0;
};

struct Units {
    std::vector<Unit> units = {};
};

// Out of the room they are in, as Arcturus's kickHabbo: told so (unless not told), and walked to the door.
struct Kick {
    int32_t user_id = 0;
    bool not_told = false;
};

// Out of the room they are in, and into this one past its door, lock and limit (only a ban keeps them out), as a summons: the
// client is sent there (ForwardToRoom).
struct Forward {
    int32_t user_id = 0;
    int32_t room_id = 0;
};

// To everyone in the room: as a moderator's (ModToolIssueHandled), or a plain alert.
struct RoomAlert {
    enum class Style : int32_t {
        MODERATOR = hotel_rooms_RoomAlert_Style_MODERATOR,
        PLAIN = hotel_rooms_RoomAlert_Style_PLAIN,
    };
    int32_t room_id = 0;
    std::string text = {};
    Style style = Style{};
};

// Dancing (1 to 4), or not (0); the room is shown.
struct Dance {
    int32_t user_id = 0;
    int32_t dance = 0;
};

// What is set changes; the rest stays. invisible hides the unit from the room, or brings it back at the door, as Arcturus's
// :invisible does.
struct SetUnit {
    int32_t user_id = 0;
    std::optional<bool> can_walk = std::nullopt;
    std::optional<bool> fast_walk = std::nullopt;
    std::optional<bool> teleport = std::nullopt;
    std::optional<bool> invisible = std::nullopt;
};

// Said by the unit to everyone in the room, as Arcturus's RoomUserTalkComposer sent to the room: no chat range, filter or wired.
struct Say {
    int32_t user_id = 0;
    std::string text = {};
    int32_t bubble = 0;
    bool shout = false;
};

// Walking to the tile, as a click there.
struct WalkTo {
    int32_t user_id = 0;
    int32_t x = 0;
    int32_t y = 0;
};

// Back to its owner's inventory, as Arcturus's pickUpItem: the room is told, and the owner if they are online.
struct PickUp {
    int32_t room_id = 0;
    int32_t item_id = 0;
};

// Everyone in the room put out of it, then sent back in (Arcturus's ReloadRoomCommand), once this request is done.
struct Reload {
    int32_t room_id = 0;
};

// From now on, lines said in a room that start with prefix come to this client (as Intercepted) before they are said, and are
// said only once it gives its Verdict. Whispers never do. The first client whose prefix a line starts with has it.
struct Intercept {
    std::string prefix = {};
};

// A line said, held until its Verdict.
struct Intercepted {
    uint32_t line_id = 0;
    int32_t user_id = 0;
    int32_t room_id = 0;
    int32_t unit_id = 0;
    std::string text = {};  // as the packet had it: unfiltered, untrimmed
};

// What becomes of an intercepted line: taken (never said), or said after all.
struct Verdict {
    uint32_t line_id = 0;
    bool taken = false;
};

// To the user alone, from their own unit, while they are in a room (Arcturus's Habbo.whisper). bubble: the user's own when unset.
struct Whisper {
    int32_t user_id = 0;
    std::string text = {};
    std::optional<int32_t> bubble = std::nullopt;
};

// Each struct to its nanopb form (pointing at it, and at what arena holds: both outlive the encoding), and back.
void to_pb(const Done& m, hotel_rooms_Done& p, Arena& arena);
Done from_pb(const hotel_rooms_Done& p);
void to_pb(const GetRoom& m, hotel_rooms_GetRoom& p, Arena& arena);
GetRoom from_pb(const hotel_rooms_GetRoom& p);
void to_pb(const Room& m, hotel_rooms_Room& p, Arena& arena);
Room from_pb(const hotel_rooms_Room& p);
void to_pb(const SetRoom& m, hotel_rooms_SetRoom& p, Arena& arena);
SetRoom from_pb(const hotel_rooms_SetRoom& p);
void to_pb(const GetRights& m, hotel_rooms_GetRights& p, Arena& arena);
GetRights from_pb(const hotel_rooms_GetRights& p);
void to_pb(const Rights& m, hotel_rooms_Rights& p, Arena& arena);
Rights from_pb(const hotel_rooms_Rights& p);
void to_pb(const CountActive& m, hotel_rooms_CountActive& p, Arena& arena);
CountActive from_pb(const hotel_rooms_CountActive& p);
void to_pb(const Count& m, hotel_rooms_Count& p, Arena& arena);
Count from_pb(const hotel_rooms_Count& p);
void to_pb(const GetUnit& m, hotel_rooms_GetUnit& p, Arena& arena);
GetUnit from_pb(const hotel_rooms_GetUnit& p);
void to_pb(const Unit& m, hotel_rooms_Unit& p, Arena& arena);
Unit from_pb(const hotel_rooms_Unit& p);
void to_pb(const RefreshStatus& m, hotel_rooms_RefreshStatus& p, Arena& arena);
RefreshStatus from_pb(const hotel_rooms_RefreshStatus& p);
void to_pb(const Sit& m, hotel_rooms_Sit& p, Arena& arena);
Sit from_pb(const hotel_rooms_Sit& p);
void to_pb(const Stand& m, hotel_rooms_Stand& p, Arena& arena);
Stand from_pb(const hotel_rooms_Stand& p);
void to_pb(const Lie& m, hotel_rooms_Lie& p, Arena& arena);
Lie from_pb(const hotel_rooms_Lie& p);
void to_pb(const SetBodyRotation& m, hotel_rooms_SetBodyRotation& p, Arena& arena);
SetBodyRotation from_pb(const hotel_rooms_SetBodyRotation& p);
void to_pb(const GiveEffect& m, hotel_rooms_GiveEffect& p, Arena& arena);
GiveEffect from_pb(const hotel_rooms_GiveEffect& p);
void to_pb(const GiveHandItem& m, hotel_rooms_GiveHandItem& p, Arena& arena);
GiveHandItem from_pb(const hotel_rooms_GiveHandItem& p);
void to_pb(const Typing& m, hotel_rooms_Typing& p, Arena& arena);
Typing from_pb(const hotel_rooms_Typing& p);
void to_pb(const GetTile& m, hotel_rooms_GetTile& p, Arena& arena);
GetTile from_pb(const hotel_rooms_GetTile& p);
void to_pb(const Tile& m, hotel_rooms_Tile& p, Arena& arena);
Tile from_pb(const hotel_rooms_Tile& p);
void to_pb(const GetItems& m, hotel_rooms_GetItems& p, Arena& arena);
GetItems from_pb(const hotel_rooms_GetItems& p);
void to_pb(const Item& m, hotel_rooms_Item& p, Arena& arena);
Item from_pb(const hotel_rooms_Item& p);
void to_pb(const Items& m, hotel_rooms_Items& p, Arena& arena);
Items from_pb(const hotel_rooms_Items& p);
void to_pb(const GetUnits& m, hotel_rooms_GetUnits& p, Arena& arena);
GetUnits from_pb(const hotel_rooms_GetUnits& p);
void to_pb(const Units& m, hotel_rooms_Units& p, Arena& arena);
Units from_pb(const hotel_rooms_Units& p);
void to_pb(const Kick& m, hotel_rooms_Kick& p, Arena& arena);
Kick from_pb(const hotel_rooms_Kick& p);
void to_pb(const Forward& m, hotel_rooms_Forward& p, Arena& arena);
Forward from_pb(const hotel_rooms_Forward& p);
void to_pb(const RoomAlert& m, hotel_rooms_RoomAlert& p, Arena& arena);
RoomAlert from_pb(const hotel_rooms_RoomAlert& p);
void to_pb(const Dance& m, hotel_rooms_Dance& p, Arena& arena);
Dance from_pb(const hotel_rooms_Dance& p);
void to_pb(const SetUnit& m, hotel_rooms_SetUnit& p, Arena& arena);
SetUnit from_pb(const hotel_rooms_SetUnit& p);
void to_pb(const Say& m, hotel_rooms_Say& p, Arena& arena);
Say from_pb(const hotel_rooms_Say& p);
void to_pb(const WalkTo& m, hotel_rooms_WalkTo& p, Arena& arena);
WalkTo from_pb(const hotel_rooms_WalkTo& p);
void to_pb(const PickUp& m, hotel_rooms_PickUp& p, Arena& arena);
PickUp from_pb(const hotel_rooms_PickUp& p);
void to_pb(const Reload& m, hotel_rooms_Reload& p, Arena& arena);
Reload from_pb(const hotel_rooms_Reload& p);
void to_pb(const Intercept& m, hotel_rooms_Intercept& p, Arena& arena);
Intercept from_pb(const hotel_rooms_Intercept& p);
void to_pb(const Intercepted& m, hotel_rooms_Intercepted& p, Arena& arena);
Intercepted from_pb(const hotel_rooms_Intercepted& p);
void to_pb(const Verdict& m, hotel_rooms_Verdict& p, Arena& arena);
Verdict from_pb(const hotel_rooms_Verdict& p);
void to_pb(const Whisper& m, hotel_rooms_Whisper& p, Arena& arena);
Whisper from_pb(const hotel_rooms_Whisper& p);

// The rooms module's calls, each with what it answers (Done: its status alone). Every call of Request, under its name: the typed
// API (hotel/rooms/rooms.api.hpp, hotel/api/client.hpp) is written from it by scripts/gen_protos.sh.
class Api {
public:
    static constexpr uint32_t MODULE = hotel_api_Request_rooms_tag;  // Grants::module<Api>()

    explicit Api(Local& local) : local_(local) {}

    // Each call: false when the hotel would not take it (its queue is full, or the client is disconnected), and then is
    // not called. then gets the answer on the client's thread; none, and the answer is not waited for.

    // A room, by id.
    bool get_room(const GetRoom& request, Then<Room> then = {}) const;
    // What is set changes, and is saved; the rest stays. hide_wired removes the wired from everyone's view, or shows it again.
    bool set_room(const SetRoom& request, Then<Done> then = {}) const;
    // What the user may do in the room.
    bool get_rights(const GetRights& request, Then<Rights> then = {}) const;
    bool get_unit(const GetUnit& request, Then<Unit> then = {}) const;
    // A tile of the room's map. exists is false off the map, and the rest is unset.
    bool get_tile(const GetTile& request, Then<Tile> then = {}) const;
    // The room's furniture, floor and wall, in the room's order.
    bool get_items(const GetItems& request, Then<Items> then = {}) const;
    // How many rooms are loaded.
    bool count_active(const CountActive& request, Then<Count> then = {}) const;
    // From now on, lines said in a room that start with prefix come to this client (as Intercepted) before they are said, and are
    // said only once it gives its Verdict. Whispers never do. The first client whose prefix a line starts with has it.
    bool intercept(const Intercept& request, Then<Done> then = {}) const;
    // What becomes of an intercepted line: taken (never said), or said after all.
    bool verdict(const Verdict& request, Then<Done> then = {}) const;
    // To the user alone, from their own unit, while they are in a room (Arcturus's Habbo.whisper). bubble: the user's own when unset.
    bool whisper(const Whisper& request, Then<Done> then = {}) const;
    // Typing, or not: the room is shown.
    bool typing(const Typing& request, Then<Done> then = {}) const;
    // Arcturus's updateHabbo: no longer sitting where there is nothing to sit on, and its status sent to the room.
    bool refresh_status(const RefreshStatus& request, Then<Done> then = {}) const;
    // Arcturus's makeSit: sat on the floor on a straight rotation, unless it already sits or may not here.
    bool sit(const Sit& request, Then<Done> then = {}) const;
    // makeStand: up off the floor or a chair (not off a bed one may sit on), on a straight rotation.
    bool stand(const Stand& request, Then<Done> then = {}) const;
    // Lying where it is (the LAY status), its status sent to the room.
    bool lie(const Lie& request, Then<Done> then = {}) const;
    // Turned, nothing sent: the next status shows it.
    bool set_body_rotation(const SetBodyRotation& request, Then<Done> then = {}) const;
    // The effect (0 for none) for that many seconds, or for ever; the room is told.
    bool give_effect(const GiveEffect& request, Then<Done> then = {}) const;
    bool give_hand_item(const GiveHandItem& request, Then<Done> then = {}) const;
    // Back to its owner's inventory, as Arcturus's pickUpItem: the room is told, and the owner if they are online.
    bool pick_up(const PickUp& request, Then<Done> then = {}) const;
    // Everyone in the room put out of it, then sent back in (Arcturus's ReloadRoomCommand), once this request is done.
    bool reload(const Reload& request, Then<Done> then = {}) const;
    // The users' units in the room, in the order they came in.
    bool get_units(const GetUnits& request, Then<Units> then = {}) const;
    // Out of the room they are in, as Arcturus's kickHabbo: told so (unless not told), and walked to the door.
    bool kick(const Kick& request, Then<Done> then = {}) const;
    // Out of the room they are in, and into this one past its door, lock and limit (only a ban keeps them out), as a summons: the
    // client is sent there (ForwardToRoom).
    bool forward(const Forward& request, Then<Done> then = {}) const;
    // To everyone in the room: as a moderator's (ModToolIssueHandled), or a plain alert.
    bool room_alert(const RoomAlert& request, Then<Done> then = {}) const;
    // Dancing (1 to 4), or not (0); the room is shown.
    bool dance(const Dance& request, Then<Done> then = {}) const;
    // What is set changes; the rest stays. invisible hides the unit from the room, or brings it back at the door, as Arcturus's
    // :invisible does.
    bool set_unit(const SetUnit& request, Then<Done> then = {}) const;
    // Said by the unit to everyone in the room, as Arcturus's RoomUserTalkComposer sent to the room: no chat range, filter or wired.
    bool say(const Say& request, Then<Done> then = {}) const;
    // Walking to the tile, as a click there.
    bool walk_to(const WalkTo& request, Then<Done> then = {}) const;

    // From now on, this module's events (those sent to every client that subscribed; some come unasked).
    bool subscribe() const { return local_.subscribe({hotel_api_Event_rooms_tag}); }
    // A line said, held until its Verdict.
    void on_intercepted(std::function<void(const Intercepted&)> f) { on_intercepted_ = std::move(f); }

    // An event of this module, to its handler (Client calls it).
    void dispatch(const hotel_rooms_Event& event) const;

private:
    Local& local_;
    std::function<void(const Intercepted&)> on_intercepted_;
};

// The module's events, from the hotel: to every client that subscribed to the module, or to one.
void publish(::hotel::api::Api& api, const Intercepted& event);
void send(::hotel::api::Api& api, ClientId to, const Intercepted& event);

}  // namespace hotel::api::rooms

namespace hotel::api {

template <>
struct CallOf<rooms::GetRoom> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_get_room_tag;
};
template <>
struct CallOf<rooms::SetRoom> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_set_room_tag;
};
template <>
struct CallOf<rooms::GetRights> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_get_rights_tag;
};
template <>
struct CallOf<rooms::GetUnit> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_get_unit_tag;
};
template <>
struct CallOf<rooms::GetTile> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_get_tile_tag;
};
template <>
struct CallOf<rooms::GetItems> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_get_items_tag;
};
template <>
struct CallOf<rooms::CountActive> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_count_active_tag;
};
template <>
struct CallOf<rooms::Intercept> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_intercept_tag;
};
template <>
struct CallOf<rooms::Verdict> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_verdict_tag;
};
template <>
struct CallOf<rooms::Whisper> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_whisper_tag;
};
template <>
struct CallOf<rooms::Typing> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_typing_tag;
};
template <>
struct CallOf<rooms::RefreshStatus> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_refresh_status_tag;
};
template <>
struct CallOf<rooms::Sit> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_sit_tag;
};
template <>
struct CallOf<rooms::Stand> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_stand_tag;
};
template <>
struct CallOf<rooms::Lie> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_lie_tag;
};
template <>
struct CallOf<rooms::SetBodyRotation> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_set_body_rotation_tag;
};
template <>
struct CallOf<rooms::GiveEffect> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_give_effect_tag;
};
template <>
struct CallOf<rooms::GiveHandItem> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_give_hand_item_tag;
};
template <>
struct CallOf<rooms::PickUp> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_pick_up_tag;
};
template <>
struct CallOf<rooms::Reload> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_reload_tag;
};
template <>
struct CallOf<rooms::GetUnits> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_get_units_tag;
};
template <>
struct CallOf<rooms::Kick> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_kick_tag;
};
template <>
struct CallOf<rooms::Forward> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_forward_tag;
};
template <>
struct CallOf<rooms::RoomAlert> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_room_alert_tag;
};
template <>
struct CallOf<rooms::Dance> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_dance_tag;
};
template <>
struct CallOf<rooms::SetUnit> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_set_unit_tag;
};
template <>
struct CallOf<rooms::Say> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_say_tag;
};
template <>
struct CallOf<rooms::WalkTo> {
    static constexpr uint32_t module = hotel_api_Request_rooms_tag;
    static constexpr uint32_t call = hotel_rooms_Request_walk_to_tag;
};

}  // namespace hotel::api

namespace hotel {
struct Hotel;
}

namespace hotel::rooms_api {

// What the hotel serves (hotel/rooms/api.cpp defines each), on the game thread: the request, and where its
// answer goes (once, now or later).
void get_room(Hotel& h, const ::hotel::api::rooms::GetRoom& request, api::Answer<::hotel::api::rooms::Room> answer);
void set_room(Hotel& h, const ::hotel::api::rooms::SetRoom& request, api::Answer<::hotel::api::rooms::Done> answer);
void get_rights(Hotel& h, const ::hotel::api::rooms::GetRights& request, api::Answer<::hotel::api::rooms::Rights> answer);
void get_unit(Hotel& h, const ::hotel::api::rooms::GetUnit& request, api::Answer<::hotel::api::rooms::Unit> answer);
void get_tile(Hotel& h, const ::hotel::api::rooms::GetTile& request, api::Answer<::hotel::api::rooms::Tile> answer);
void get_items(Hotel& h, const ::hotel::api::rooms::GetItems& request, api::Answer<::hotel::api::rooms::Items> answer);
void count_active(Hotel& h, const ::hotel::api::rooms::CountActive& request, api::Answer<::hotel::api::rooms::Count> answer);
void intercept(Hotel& h, const ::hotel::api::rooms::Intercept& request, api::Answer<::hotel::api::rooms::Done> answer);
void verdict(Hotel& h, const ::hotel::api::rooms::Verdict& request, api::Answer<::hotel::api::rooms::Done> answer);
void whisper(Hotel& h, const ::hotel::api::rooms::Whisper& request, api::Answer<::hotel::api::rooms::Done> answer);
void typing(Hotel& h, const ::hotel::api::rooms::Typing& request, api::Answer<::hotel::api::rooms::Done> answer);
void refresh_status(Hotel& h, const ::hotel::api::rooms::RefreshStatus& request, api::Answer<::hotel::api::rooms::Done> answer);
void sit(Hotel& h, const ::hotel::api::rooms::Sit& request, api::Answer<::hotel::api::rooms::Done> answer);
void stand(Hotel& h, const ::hotel::api::rooms::Stand& request, api::Answer<::hotel::api::rooms::Done> answer);
void lie(Hotel& h, const ::hotel::api::rooms::Lie& request, api::Answer<::hotel::api::rooms::Done> answer);
void set_body_rotation(Hotel& h, const ::hotel::api::rooms::SetBodyRotation& request, api::Answer<::hotel::api::rooms::Done> answer);
void give_effect(Hotel& h, const ::hotel::api::rooms::GiveEffect& request, api::Answer<::hotel::api::rooms::Done> answer);
void give_hand_item(Hotel& h, const ::hotel::api::rooms::GiveHandItem& request, api::Answer<::hotel::api::rooms::Done> answer);
void pick_up(Hotel& h, const ::hotel::api::rooms::PickUp& request, api::Answer<::hotel::api::rooms::Done> answer);
void reload(Hotel& h, const ::hotel::api::rooms::Reload& request, api::Answer<::hotel::api::rooms::Done> answer);
void get_units(Hotel& h, const ::hotel::api::rooms::GetUnits& request, api::Answer<::hotel::api::rooms::Units> answer);
void kick(Hotel& h, const ::hotel::api::rooms::Kick& request, api::Answer<::hotel::api::rooms::Done> answer);
void forward(Hotel& h, const ::hotel::api::rooms::Forward& request, api::Answer<::hotel::api::rooms::Done> answer);
void room_alert(Hotel& h, const ::hotel::api::rooms::RoomAlert& request, api::Answer<::hotel::api::rooms::Done> answer);
void dance(Hotel& h, const ::hotel::api::rooms::Dance& request, api::Answer<::hotel::api::rooms::Done> answer);
void set_unit(Hotel& h, const ::hotel::api::rooms::SetUnit& request, api::Answer<::hotel::api::rooms::Done> answer);
void say(Hotel& h, const ::hotel::api::rooms::Say& request, api::Answer<::hotel::api::rooms::Done> answer);
void walk_to(Hotel& h, const ::hotel::api::rooms::WalkTo& request, api::Answer<::hotel::api::rooms::Done> answer);

// A request to the module, to its handler (hotel/api/api.cpp calls it): BAD_REQUEST for a call it does not know.
void serve(Hotel& h, const api::Reply& reply, const hotel_rooms_Request& request);

}  // namespace hotel::rooms_api
