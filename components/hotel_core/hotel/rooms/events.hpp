// What happens in a room, published on RoomStore::events (h.rooms.events) by the rooms module and heard by the features: furniture's
// interactions, wired, pets, bots, groups, moderation. The hotel-wide events, about users and the stores, are on Hotel::events
// (hotel/events.hpp). Same bus, same rules (core/events.hpp): listeners run in the order added, synchronously, on the game thread.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/events.hpp"

struct cJSON;  // a saved record (hotel/common/record.hpp)

namespace hotel {

struct Hotel;
struct User;
struct Room;
struct RoomItem;
struct RoomUnit;

// ---- A room's life: loaded, ticking, unloaded, saved (hotel/rooms/entry.cpp, cycle.cpp, furniture.hpp, record.cpp) ----

// The room is loaded, for its first user to enter it since it was last unloaded (Arcturus's loadData): unit ids start again from 0,
// and what lives in the room (its pets) takes its units, before any user. Its model may not be loaded yet.
struct RoomStarted {
    Room& room;
};

// One of the room's ticks (hotel/rooms/cycle.hpp), with someone in it, before its units move.
struct RoomTicked {
    Room& room;
};

// The tick's steps are taken: a unit that is not a user (a pet) does its part (hotel/pets/), and adds its index in room.units to
// updated when its status changed, for the tick's RoomUserStatus.
struct UnitsStepped {
    Room& room;
    std::vector<uint16_t>& updated;
};

// The tick's steps are taken and shown: a unit that walked up to something may act on it now, as Arcturus's walk tasks do as soon
// as they find the unit there.
struct StepsShown {
    Room& room;
};

// The room is empty, and its items are about to let their definitions go (hotel/rooms/furniture.hpp): what is under way ends now.
struct RoomItemsUnloading {
    Room& room;
};

// The room is unloaded (Arcturus's dispose): its units that were not users (pets) go, to come back when it is loaded again.
struct RoomDisposed {
    Room& room;
};

// The room is being saved, or a saved room loaded after the store restored it (RoomStore::restore), as a user is (UserSaving and
// UserLoading, hotel/events.hpp): each listener writes its part of record, and reads it back.
struct RoomSaving {
    const Room& room;
    cJSON* record;
};
struct RoomLoading {
    Room& room;
    const cJSON* record;
};

// ---- Entering and leaving (hotel/rooms/entry.cpp) ----

// The unit has just been added to the room, and everyone in it, the newcomer too, has been sent it; the newcomer has not been sent
// the room's furniture yet. What the unit wears or carries from the user is put on it here.
struct UnitEntered {
    Room& room;
    RoomUnit& unit;
};

// The user entering the room has been sent its users: its bots are sent now, as Arcturus sends them before the room's pane
// (hotel/bots/).
struct UsersShown {
    Room& room;
    User& user;
};

// The user entering the room has been sent its users and furniture: the units that are not users (pets) are sent now, as Arcturus
// sends them after the floor items.
struct OtherUnitsShowing {
    Room& room;
    User& user;
};

// The user has entered the room and been sent all of it.
struct RoomEntered {
    Room& room;
    User& user;
};

// A visitor has left the room (out of it, or sent out by a ban): Arcturus's leaveRoom, which counts the visit for the owner.
struct VisitorLeft {
    Room& room;
    User& visitor;
};

// The level of rights the user is getting in the room (hotel/rooms/rights.hpp's send_rights), for anyone but its owners: RIGHTS
// with the room's rights, otherwise none. A listener may change it: a group's room gives its members the group's.
struct RightsFiguring {
    Room& room;
    User& user;
    int32_t& level;
};

// ---- Furniture: told by the room code (hotel/rooms/furniture.hpp), heard by the interactions (hotel/items/interactions/) and wired ----

// The room's items, or one just added, have been sent: Arcturus rewrites some items' data the first time it sends it.
struct FurnitureShown {
    Room& room;
};

// A user in the room clicked one of its items (ToggleFloorItem, ToggleWallItem), which has its definition; state is what the client
// asked for. The room does nothing else with a click but, for a wall item, send it as it is afterwards (Arcturus's updateItem).
struct FurnitureClicked {
    Room& room;
    User& user;
    RoomItem& item;
    int32_t state;
};

// The user put one of their items down in the room, floor or wall, before it is shown (a floor item) or after (a wall item), as
// Arcturus's onPlace comes.
struct FurniturePlaced {
    Room& room;
    User& owner;
    RoomItem& item;
};

// The item is about to be picked up into its owner's inventory, still in the room (Arcturus's onPickUp).
struct FurniturePickingUp {
    Room& room;
    RoomItem& item;
};

// The user put a sticky up in the room (hotel/items/interactions/postit.cpp).
struct StickyPlaced {
    Room& room;
    User& author;
};

// The user put wallpaper, a floor or a landscape (part: "wallpaper", "floor", "landscape") onto the room, before it is shown.
struct RoomPainted {
    Room& room;
    User& user;
    std::string_view part;
};

// ---- Walking: told by hotel/rooms/walking.hpp, for what furniture does to those who walk over it ----

// A unit is stepping off the item at the top of its tile, onto a tile the item does not cover (Arcturus's onWalkOff, in
// RoomUnit.cycle): it still stands where it was. Listeners must not add or remove the room's units or items (the tick is going through
// them).
struct UnitWalkedOff {
    Room& room;
    RoomUnit& unit;
    RoomItem& item;
};

// A unit has stepped onto a tile whose top item (or tallest chair) is this one, from a tile it does not cover (Arcturus's onWalkOn).
// The same rules as UnitWalkedOff.
struct UnitWalkedOn {
    Room& room;
    RoomUnit& unit;
    RoomItem& item;
};

// ---- Chat and moderation in the room (hotel/rooms/chat.cpp, rights.cpp, the rooms API) ----

// The user is saying something aloud in the room (talk or a shout), after the room's mutes and before anyone hears it: taken, the
// room hears nothing (a wired trigger heard it instead, and the user alone sees what they said).
struct UnitSaying {
    Room& room;
    RoomUnit& unit;
    std::string_view message;
    bool& taken;
};

// A line said aloud (talk or a shout), offered to the chat commands (hotel/commands/api.hpp) before the room's API clients intercept
// it: said as the packet had it, message as it would be said. Taken, it goes no further: a command has it.
struct CommandOffered {
    Room& room;
    RoomUnit& unit;
    std::string_view said;
    const std::string& message;
    int32_t emotion;
    int32_t bubble;
    bool shout;
    bool& taken;
};

// The user said something in the room (Talk, Shout or Whisper; to: who a whisper was to, otherwise 0), as they wrote it, whether
// anyone heard it or not: what moderation logs (Arcturus's chatlogs_room). Published after the room has handled it.
struct UserChatted {
    Room& room;
    User& user;
    std::string_view message;
    int32_t to = 0;
};

// by kicked target out of the room.
struct UserKicked {
    Room& room;
    User& by;
    User& target;
};

// by muted target in the room for some minutes.
struct UserMuted {
    Room& room;
    User& by;
    User& target;
    int32_t minutes;
};

// The room's wired was hidden or shown again (Room::hide_wired, already set): the wired module (hotel/wired/) shows the room the
// change.
struct RoomWiredHidden {
    Room& room;
    bool hidden;
};

using RoomEvents = core::EventBus<Hotel, RoomStarted, RoomTicked, UnitsStepped, StepsShown, RoomItemsUnloading, RoomDisposed, RoomSaving,
                                  RoomLoading, UnitEntered, UsersShown, OtherUnitsShowing, RoomEntered, VisitorLeft, RightsFiguring,
                                  FurnitureShown, FurnitureClicked, FurniturePlaced, FurniturePickingUp, StickyPlaced, RoomPainted,
                                  UnitWalkedOff, UnitWalkedOn, UnitSaying, CommandOffered, UserChatted, UserKicked, UserMuted,
                                  RoomWiredHidden>;

}  // namespace hotel
