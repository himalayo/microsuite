// The hotel's events (core/events.hpp), published on Hotel::events. The hotel's own listeners are added, in the order they are
// told, by the Hotel constructor (hotel/hotel.cpp); others, a platform's, can be added after them at start-up.
#pragma once

#include <cstdint>
#include <span>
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
namespace inventory {
struct Badge;
}
namespace api::users {
struct Details;  // hotel/users/users.api.hpp
}

// What changed about a user (changed:: bits, hotel/users/users.hpp), once the event that changed it is done: all of that event's
// changes to the user together, once (hotel/users/user_events.hpp). A listener may change users itself: those changes are published
// after this round.
struct UserChanged {
    const User& user;
    uint32_t what;
};

// The user is about to be removed (hotel::remove_user), and is still in the store: each listener lets go of what it holds of them,
// so nothing points at the user once they are gone. Listeners must not remove users themselves.
struct UserRemoving {
    User& user;
};

// Something between users a and b changed in Hotel::friends: their friendship, a relation either picked, or a friend request
// either way. Published at once, after the change, as often as it changes.
struct FriendsChanged {
    int32_t a, b;
};

// A room was created or removed, or a saved field of it changed (RoomStore::changed). Published at once; the room may be gone.
struct RoomChanged {
    int32_t room_id;
};

// A ticket was made, changed or closed (hotel/moderation/tickets.hpp's TicketStore::changed). Published at once; the ticket may be
// gone.
struct TicketChanged {
    int32_t ticket_id;
};

// A forum thread, a post or a group's forum views were made, changed or removed (hotel/forums/forum.hpp's ForumStore). Published at
// once; it may be gone.
struct ForumThreadChanged {
    int32_t thread_id;
};
struct ForumPostChanged {
    int32_t post_id;
};
struct ForumViewsChanged {
    int32_t group_id;
};

// Once a second, from the platform's housekeeping (hotel::housekeeping), for what is done by the clock. now_s is
// core::now_us()'s, in seconds.
struct Housekeeping {
    int64_t now_s;
};

// A group was created or removed, or something saved of it changed (GroupStore::changed): who is in it, its look, its settings, whose
// favourite it is. Published at once; the group may be gone.
struct GroupChanged {
    int32_t group_id;
};

// The level of rights the user is getting in the room (hotel/rooms/rights.hpp's send_rights), for anyone but its owners: RIGHTS
// with the room's rights, otherwise none. A listener may change it: a group's room gives its members the group's.
struct RightsFiguring {
    Room& room;
    User& user;
    int32_t& level;
};

// One of the groups a user's profile lists (Arcturus's UserProfileComposer): colours by value.
struct ProfileGroup {
    int32_t id = 0;
    std::string name, badge, colour_one, colour_two;
    bool favourite = false;
    int32_t owner_id = 0;
    bool owned = false;
};

// The user's profile is being shown to the viewer: listeners add the groups it lists, in the order shown, and what the messenger knows
// of them (hotel/messenger/): how many friends the user has, and whether the viewer is one or has asked to be.
struct ProfileShowing {
    const User& user;
    const User& viewer;
    std::vector<ProfileGroup>& groups;
    int32_t& friends;
    bool& viewer_is_friend;
    bool& viewer_requested;
};

// A user is being described for the staff (the users API's Describe, hotel/users/api.cpp): listeners fill in what their module keeps
// of the user (moderation: their bans).
struct UserDescribing {
    const User& user;
    api::users::Details& details;
};

// ---- room furniture: told by the room code (hotel/rooms/furniture.hpp), heard by the interactions (hotel/items/interactions/) ----

// A user in the room clicked one of its items (ToggleFloorItem, ToggleWallItem), which has its definition; state is what the client
// asked for. The room does nothing else with a click but, for a wall item, send it as it is afterwards (Arcturus's updateItem).
struct FurnitureClicked {
    Room& room;
    User& user;
    RoomItem& item;
    int32_t state;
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

// A pet was made, changed or removed (hotel/pets/pet.hpp's PetStore::changed). Published at once; the pet may be gone.
struct PetChanged {
    int32_t pet_id;
};

// A marketplace offer was made, changed or removed (hotel/marketplace/market.hpp).
struct MarketOfferChanged {
    int32_t offer_id;
};

// A bot was made, changed or removed (hotel/bots/bot.hpp's BotStore::changed).
struct BotChanged {
    int32_t bot_id;
};

// The room is loaded, for its first user to enter it since it was last unloaded (Arcturus's loadData): unit ids start again from 0,
// and what lives in the room (its pets) takes its units, before any user. Its model may not be loaded yet.
struct RoomStarted {
    Room& room;
};

// The room is unloaded (Arcturus's dispose): its units that were not users (pets) go, to come back when it is loaded again.
struct RoomDisposed {
    Room& room;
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

// The room is empty, and its items are about to let their definitions go (hotel/rooms/furniture.hpp): what is under way ends now.
struct RoomItemsUnloading {
    Room& room;
};

// The room's items, or one just added, have been sent: Arcturus rewrites some items' data the first time it sends it.
struct FurnitureShown {
    Room& room;
};

// ---- walking: told by hotel/rooms/walking.hpp, for what furniture does to those who walk over it ----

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

// ---- logging in and out (hotel/login.hpp) ----

// A login for the user is about to take over (hotel/login.cpp): a listener may refuse it, as moderation does a banned user's. When
// refused, the login goes no further and the connection is closed; nothing else of the user changes.
struct LoginChecking {
    User& user;
    bool& refused;
};

// A login for the user is taking over, before it is linked to them: any older connection of theirs is closing, so nothing sent to
// the user now reaches a client. What the user was doing in the hotel ends here (out of their room); what they own wakes up.
struct UserLoggingIn {
    User& user;
};

// The user has logged in, and been sent the login packets; what comes after a Redis round trip comes after this. Listeners send in
// the order they were added: the navigator's default searches come last.
struct UserLoggedIn {
    User& user;
};

// The user's client named its user (Arcturus's UsernameEvent; Nitro sends it as it asks for whom the user ignores, once logged in):
// when Arcturus counts the user's login for the login achievements, and makes the progress queued while they were offline.
struct UserNamed {
    User& user;
};

// The user's last connection has closed and they are offline (User::online is false): what they were doing ends, and what they own
// may sleep. Not published for an older connection a newer login replaced.
struct UserLoggedOut {
    User& user;
};

// ---- rooms: told by hotel/rooms/entry.cpp ----

// The unit has just been added to the room, and everyone in it, the newcomer too, has been sent it; the newcomer has not been sent
// the room's furniture yet. What the unit wears or carries from the user is put on it here.
struct UnitEntered {
    Room& room;
    RoomUnit& unit;
};

// The user has entered the room and been sent all of it.
struct RoomEntered {
    Room& room;
    User& user;
};

// ---- what users change about themselves that rooms show (hotel/rooms/listeners.cpp) ----

// The user chose the effect they wear (inventory::UserEffectComponent::selected, 0 for none), or chose one again after it ran out:
// told before the user is.
struct EffectChosen {
    User& user;
};

// The user changed the badges they wear (inventory::BadgesComponent::wear): worn, in the order the client gave them.
struct BadgesWorn {
    User& user;
    std::span<const inventory::Badge* const> worn;
};

// The user's progress in an achievement went up (and is not yet shown to them): Arcturus's talent tracks look at it then
// (hotel/users/talents.hpp).
struct AchievementProgressed {
    User& user;
    int32_t achievement_id;
};

// The user reached a new level of an achievement, its badge, score and reward theirs already.
struct AchievementLevelledUp {
    User& user;
    int32_t achievement_id;
    int32_t level;
};

// ---- what users do, for what counts it (hotel/users/achievement_rules.hpp) ----

// The user has just become a Habbo Club member, having had no current period (Arcturus's SubscriptionHabboClub.onCreated).
struct ClubJoined {
    User& user;
};

// a and b have just become friends.
struct FriendshipMade {
    User& a;
    User& b;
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

// A visitor has left the room (out of it, or sent out by a ban): Arcturus's leaveRoom, which counts the visit for the owner.
struct VisitorLeft {
    Room& room;
    User& visitor;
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

// The room's wired was hidden or shown again (Room::hide_wired, already set): the wired module (hotel/wired/) shows the room the
// change.
struct RoomWiredHidden {
    Room& room;
    bool hidden;
};

// The user said something in the room (Talk, Shout or Whisper; to: who a whisper was to, otherwise 0), as they wrote it, whether
// anyone heard it or not: what moderation logs (Arcturus's chatlogs_room). Published after the room has handled it.
struct UserChatted {
    Room& room;
    User& user;
    std::string_view message;
    int32_t to = 0;
};

// The user opened the room settings' moderation tab (it asks for a room's ban list).
struct RoomModerationSeen {
    User& user;
};

// The user saved new clothes (hotel/users/appearance.hpp), shown already.
struct LookSaved {
    User& user;
};

// The user saved a motto (hotel/users/appearance.hpp), shown already; also when it was too long to keep, as Arcturus counts it.
struct MottoSaved {
    User& user;
};

// by gave target, in the same room, one of their respects, shown already.
struct RespectGiven {
    User& by;
    User& target;
};

// The user was renamed (UserStore::rename) from old_name, which is no longer theirs. Their login, rooms and friends follow.
struct UserRenamed {
    User& user;
    std::string old_name;
};

// by ignored target, in the same room, and has been told.
struct UserIgnored {
    User& by;
    User& target;
};

// ---- saving (hotel/persist): each module writes its part of the record, and reads it back (hotel/common/record.hpp) ----

// The user is being saved: listeners add their fields to record, a JSON object, in the order they were added. Listeners must not
// change the user.
struct UserSaving {
    const User& user;
    cJSON* record;
};

// A saved user is being loaded from record, after the store restored them by id and name: each listener reads back what it wrote,
// keeping what the user has for what the record lacks. Their changes are not published (the user is loaded, not changed).
struct UserLoading {
    User& user;
    const cJSON* record;
};

// The same for a room (RoomStore::restore).
struct RoomSaving {
    const Room& room;
    cJSON* record;
};
struct RoomLoading {
    Room& room;
    const cJSON* record;
};

using Events = core::EventBus<Hotel, UserChanged, UserRemoving, FriendsChanged, RoomChanged, FurnitureClicked, RoomTicked, UnitsStepped,
                              RoomStarted, RoomDisposed, OtherUnitsShowing, UsersShown, StepsShown, PetChanged, BotChanged, MarketOfferChanged,
                              RoomItemsUnloading, FurnitureShown, UnitWalkedOff, UnitWalkedOn, UserLoggingIn, UserLoggedIn, UserLoggedOut,
                              UnitEntered, RoomEntered, EffectChosen, BadgesWorn, AchievementProgressed, AchievementLevelledUp, ClubJoined, FriendshipMade,
                              FurniturePlaced, FurniturePickingUp, StickyPlaced, RoomPainted, VisitorLeft, UserKicked, UserMuted, RoomModerationSeen,
                              LookSaved, MottoSaved, RespectGiven, UserIgnored, UserRenamed, UserSaving, UserLoading, RoomSaving,
                              RoomLoading, GroupChanged, RightsFiguring, ProfileShowing, TicketChanged, ForumThreadChanged, ForumPostChanged, ForumViewsChanged, Housekeeping, LoginChecking,
                              UserChatted, UnitSaying, UserNamed, UserDescribing, CommandOffered, RoomWiredHidden>;

}  // namespace hotel
