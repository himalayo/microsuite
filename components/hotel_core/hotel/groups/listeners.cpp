// What groups do as rooms and users change (hotel/groups/handlers.hpp's listen_groups).
#include <algorithm>
#include <vector>

#include "hotel/events.hpp"
#include "hotel/groups/composers.hpp"
#include "hotel/groups/group.hpp"
#include "hotel/groups/handlers.hpp"
#include "hotel/groups/membership.hpp"
#include "hotel/groups/parts.hpp"
#include "hotel/hotel.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

// In a group's room, a level from the group instead (Arcturus's refreshRightsForHabbo, whose rights count only in rooms without one).
void group_rights(Hotel&, const RightsFiguring& e) {
    if (e.room.group) e.level = group_rights_level(*group_of(e.room.group), e.user.id);
}

// The groups one is in, each with its colours: Arcturus shows the symbol colour for both.
void profile_groups(Hotel& h, const ProfileShowing& e) {
    for (const int32_t id : groups_of(e.user).ids) {
        const Group* g = h.groups.find(id);
        if (!g || !g->has_member(e.user.id)) continue;
        e.groups.push_back({g->id, g->name, g->badge, std::string(h.groups.colours.symbol(g->colour_one)),
                            std::string(h.groups.colours.symbol(g->colour_two)), e.user.favourite_group == g, g->owner_id,
                            g->owner_id == e.user.id});
    }
}

// The badges of the groups worn in the room, to who just came in (Arcturus's RoomManager, after the units).
void badges_worn(Hotel&, const RoomEntered& e) {
    std::vector<const Group*> worn;
    for (const RoomUnit& unit : e.room.users())
        if (const Group* g = group_of(unit.user->favourite_group); g && std::ranges::find(worn, g) == worn.end()) worn.push_back(g);
    send_to(e.user, RoomUsersGuildBadgesComposer{std::move(worn)});
}

// A removed user's groups go, those they were in lose them.
void user_removing(Hotel& h, const UserRemoving& e) {
    for (const int32_t id : std::vector<int32_t>(groups_of(e.user).ids)) {
        Group* g = h.groups.find(id);
        if (!g) continue;
        if (g->owner_id == e.user.id) delete_group(h, *g);
        else remove_member(h, *g, e.user.id);
    }
}

// A removed room's group goes with it.
void room_changed(Hotel& h, const RoomChanged& e) {
    if (h.rooms.find(e.room_id)) return;
    for (Group& g : h.groups.all())
        if (g.room_id == e.room_id) return delete_group(h, g);
}

}  // namespace

void listen_groups(Hotel& h) {
    // Once there is a group; again while Redis could not be read.
    h.events.listen<Housekeeping>([](Hotel& h, const Housekeeping&) {
        if (h.groups.size() > 0) load_group_colours(h);
    });
    h.rooms.events.listen<RightsFiguring>(group_rights);
    h.events.listen<ProfileShowing>(profile_groups);
    h.rooms.events.listen<RoomEntered>(badges_worn);
    h.events.listen<UserRemoving>(user_removing);
    h.events.listen<RoomChanged>(room_changed);
}

}  // namespace hotel
