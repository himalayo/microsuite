#include "hotel/groups/membership.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "core/clock.hpp"
#include "hotel/groups/group.hpp"
#include "hotel/groups/parts.hpp"
#include "hotel/hotel.hpp"
#include "hotel/rooms/rights.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

void forget(User& u, const Group& g) {
    std::erase(groups_of(u).ids, g.id);
    if (u.favourite_group == &g) u.favourite_group = nullptr;
}

}  // namespace

Group& create_group(Hotel& h, User& owner, Room& room, std::string_view name, std::string_view description, std::string badge,
                    int32_t colour_one, int32_t colour_two) {
    const int64_t now_s = core::now_us() / core::US_PER_S;
    Group& g = h.groups.create();
    g.owner_id = owner.id;
    g.room_id = room.id;
    g.name = name;
    g.description = description;
    g.badge = std::move(badge);
    g.colour_one = colour_one;
    g.colour_two = colour_two;
    g.created_s = now_s;
    g.members.push_back({owner.id, GroupRank::Owner, now_s});
    groups_of(owner).ids.push_back(g.id);
    room.group = &g;
    load_group_colours(h);  // the first group's: its list and profile entries show them
    return g;
}

void delete_group(Hotel& h, Group& g) {
    for (const GroupMember& m : g.members)
        if (User* u = h.users.find_by_id(m.user_id)) forget(*u, g);
    if (Room* room = h.rooms.find(g.room_id); room && room->group == &g) room->group = nullptr;
    h.groups.remove(g.id);
}

void set_member(Hotel& h, Group& g, int32_t user_id, GroupRank rank, int64_t now_s) {
    if (GroupMember* m = g.member(user_id)) {
        if (m->rank == GroupRank::Owner || m->rank == rank) return;
        if (m->rank == GroupRank::Requested) m->since_s = now_s;  // joined now, as Arcturus's accepted member_since
        m->rank = rank;
    } else {
        g.members.push_back({user_id, rank, now_s});
        if (User* u = h.users.find_by_id(user_id)) groups_of(*u).ids.push_back(g.id);
    }
    h.groups.changed(g);
}

void remove_member(Hotel& h, Group& g, int32_t user_id) {
    if (user_id == g.owner_id) return;
    const size_t removed = std::erase_if(g.members, [user_id](const GroupMember& m) { return m.user_id == user_id; });
    if (!removed) return;
    if (User* u = h.users.find_by_id(user_id)) forget(*u, g);
    h.groups.changed(g);
}

void set_favourite(Hotel& h, User& u, const Group* g) {
    const GroupView* old = std::exchange(u.favourite_group, g && g->has_member(u.id) ? g : nullptr);
    if (old == u.favourite_group) return;
    // Saved with the group (hotel/groups/record.hpp): the one it was, and the one it is.
    if (old) h.groups.changed(*group_of(old));
    if (u.favourite_group) h.groups.changed(*group_of(u.favourite_group));
}

void link_group(Hotel& h, Group& g) {
    if (Room* room = h.rooms.find(g.room_id)) room->group = &g;
    load_group_colours(h);
    for (const GroupMember& m : g.members) {
        User* u = h.users.find_by_id(m.user_id);
        std::vector<int32_t>* ids = u ? &groups_of(*u).ids : nullptr;
        if (ids && std::ranges::find(*ids, g.id) == ids->end()) ids->push_back(g.id);
    }
}

int32_t group_rights_level(const Group& g, int32_t user_id) {
    if (g.has_admin(user_id)) return RIGHTS_GROUP_ADMIN;
    if (g.rights && g.has_member(user_id)) return RIGHTS_GROUP_RIGHTS;
    return RIGHTS_NONE;
}

}  // namespace hotel
