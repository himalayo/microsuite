#include "hotel/groups/handlers.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/catalog/composers.hpp"
#include "hotel/common/permissions.hpp"
#include "hotel/common/text.hpp"
#include "hotel/groups/composers.hpp"
#include "hotel/groups/group.hpp"
#include "hotel/groups/membership.hpp"
#include "hotel/groups/parts.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/rights.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/profile.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

namespace out = packets::out;

// GuildEditFailComposer's, GuildJoinErrorComposer's and GuildAcceptMemberErrorComposer's codes.
constexpr int32_t EDIT_ROOM_IN_USE = 0, EDIT_CLUB_REQUIRED = 2;
constexpr int32_t JOIN_GROUP_FULL = 0, JOIN_LIMIT = 1, JOIN_CLOSED = 2, JOIN_NO_REQUESTS = 3, JOIN_MEMBER_LIMIT = 5;
constexpr int32_t ACCEPT_NO_LONGER_MEMBER = 0, ACCEPT_ALREADY_ACCEPTED = 2;

int64_t now_s() { return core::now_us() / core::US_PER_S; }

// Runs the group as its owner: the owner, or staff.
bool runs(const Group& g, const User& u) { return g.owner_id == u.id || allowed(u.rank().guild_admin, false); }
// Lets others in and out: the owner, an admin, or staff.
bool manages(const Group& g, const User& u) { return g.has_admin(u.id) || allowed(u.rank().guild_admin, false); }

std::string_view username_of(Hotel& h, int32_t id) {
    const User* u = h.users.find_by_id(id);
    return u ? std::string_view{u->username()} : std::string_view{};
}

std::string_view room_name(Hotel& h, const Group& g) {
    const Room* r = h.rooms.find(g.room_id);
    return r ? std::string_view{r->name} : std::string_view{};
}

void send_information(Hotel& h, User& to, const Group& g, bool new_window = false) {
    send_to(to, GroupInformationComposer{g, to.id, to.favourite_group == &g, username_of(h, g.owner_id), room_name(h, g), new_window});
}

GroupMemberShown shown(Hotel& h, const GroupMember& m) {
    const User* u = h.users.find_by_id(m.user_id);
    return {m.rank, m.user_id, u ? u->username() : std::string{}, u ? u->look() : std::string{}, m.since_s};
}

// The user, when they are in the group's room.
bool in_group_room(const User& u, const Group& g) { return u.room && u.room->id == g.room_id; }

// Arcturus's Room.refreshGuildRightsInRoom: the level of everyone in the room but its owner and staff who own or arrange every room.
// cleared: their level from before is forgotten first, as it was the group's (has_rights counts it).
void refresh_rights(Hotel& h, Room& room, bool cleared = false) {
    for (RoomUnit& unit : room.users()) {
        User& u = *unit.user;
        if (u.id == room.owner_id || u.rank().any_room_owner == Access::Yes || u.rank().move_rotate == Access::Yes) continue;
        if (cleared) unit.rights_level = RIGHTS_NONE;
        send_rights(h, u, room);
    }
}

// Arcturus's Room.refreshGuild: GroupInformation to those in the room the group has an entry for, then their levels.
void refresh_in_room(Hotel& h, const Group& g) {
    Room* room = h.rooms.find(g.room_id);
    if (!room) return;
    for (RoomUnit& unit : room->users())
        if (g.member(unit.user->id)) send_information(h, *unit.user, g);
    refresh_rights(h, *room);
}

// A badge code from the editor's ints, as RequestGuildBuyEvent and GuildChangeBadgeEvent read them: "b" and the base, then "s"
// and each symbol, of [part][colour][position] each, while fewer than n of the ints are read.
std::string read_badge(Reader& r) {
    const int32_t n = r.i32();
    std::string badge;
    for (int32_t at = 1; at < n && r.ok() && badge.size() < 256; at += 3) {
        const int32_t part = r.i32(), colour = r.i32(), position = r.i32();
        badge += at == 1 ? 'b' : 's';
        if (part < 100) badge += '0';
        if (part < 10) badge += '0';
        badge += std::to_string(part);
        if (colour < 10) badge += '0';
        badge += std::to_string(colour) + std::to_string(position);
    }
    return badge;
}

// PurchaseOK for what is not a catalog offer (Arcturus's PurchaseOKComposer with none): an offer 0 of one product, as Nitro reads
// it. Arcturus's has an int where Nitro reads the product's limited flag, and more after it, which comes out as these.
class PurchaseOKNothingComposer : public Composer {
public:
    PurchaseOKNothingComposer() : Composer(out::PURCHASE_OK) {}

protected:
    void body(Writer& w) const override {
        w.i32(0).str("").boolean(false).i32(0).i32(0).i32(0).boolean(true);  // id, name, rent, prices, giftable
        w.i32(1).str("s").i32(0).str("").i32(1).boolean(false);              // the product: no limited edition
        w.i32(0).boolean(false);                                             // club level, bundles
    }
};

// One page of the group's members list, and how many there are in all: those of the level (0 everyone in it, 1 admins, 2 requests)
// whose name has query in it, by rank and then by when they joined, as Arcturus's query orders them. A page is GROUP_MEMBERS_PAGE of
// them (Arcturus's LIMIT gives more after the first: it counts from the offset to the page's end).
std::pair<std::vector<GroupMemberShown>, int32_t> members_page(Hotel& h, const Group& g, int32_t page, int32_t level,
                                                               std::string_view query) {
    auto listed = [level](GroupRank rank) {
        if (level == 2) return rank == GroupRank::Requested;
        if (level == 1) return rank == GroupRank::Owner || rank == GroupRank::Admin;
        return rank != GroupRank::Requested;
    };
    std::vector<const GroupMember*> found;
    for (const GroupMember& m : g.members)
        if (listed(m.rank) && text::icontains(username_of(h, m.user_id), query)) found.push_back(&m);
    std::ranges::stable_sort(found, [](const GroupMember* a, const GroupMember* b) {
        return a->rank != b->rank ? a->rank < b->rank : a->since_s < b->since_s;
    });
    std::vector<GroupMemberShown> shown_page;
    const size_t from = size_t(page) * GROUP_MEMBERS_PAGE;
    for (size_t i = from; i < found.size() && i < from + GROUP_MEMBERS_PAGE; i++) shown_page.push_back(shown(h, *found[i]));
    return {std::move(shown_page), int32_t(found.size())};
}

// A favourite changed, to the user's room when they are in one.
void show_favourite(User& u) {
    if (!u.room) return;
    if (const RoomUnit* unit = u.room->unit_of(u)) {
        if (u.favourite_group) send_room(*u.room, RoomUsersGuildBadgesComposer{{group_of(u.favourite_group)}});
        send_room(*u.room, FavoriteMembershipUpdateComposer{unit->id, group_of(u.favourite_group)});
    }
}

}  // namespace

bool on_group_information(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const bool new_window = r.boolean();
    if (!r.ok()) return false;
    if (const Group* g = h.groups.find(id)) send_information(h, *c.user, *g, new_window);
    return true;
}

bool on_group_members(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t page = std::max<int32_t>(0, r.i32());
    const std::string_view query = r.str();
    const int32_t level = r.i32();
    if (!r.ok()) return false;
    const Group* g = h.groups.find(id);
    if (!g) return true;
    auto [shown_page, total] = members_page(h, *g, page, level, query);
    return send(c, GroupMembersComposer{*g, std::move(shown_page), total, manages(*g, *c.user), page, level, query});
}

bool on_group_join(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    Group* g = h.groups.find(id);
    if (!g || g->has_member(u.id)) return true;
    if (g->state == GroupState::Closed || g->state == GroupState::LargeClosed) return send(c, GroupIntsComposer{out::GROUP_JOIN_FAILED, JOIN_CLOSED});
    // Arcturus's joinGuild: then GroupInformation whatever it did.
    const bool exclusive = g->state == GroupState::Exclusive;
    if (groups_of(u).ids.size() >= MAX_GROUPS_JOINED) send(c, GroupIntsComposer{out::GROUP_JOIN_FAILED, JOIN_LIMIT});
    else if (size_t(g->member_count()) >= MAX_GROUP_MEMBERS) send(c, GroupIntsComposer{out::GROUP_JOIN_FAILED, JOIN_GROUP_FULL});
    else if (exclusive && size_t(g->request_count()) >= MAX_GROUP_REQUESTS) send(c, GroupIntsComposer{out::GROUP_JOIN_FAILED, JOIN_NO_REQUESTS});
    else if (!g->member(u.id)) set_member(h, *g, u.id, exclusive ? GroupRank::Requested : GroupRank::Member, now_s());
    send_information(h, u, *g);
    if (in_group_room(u, *g)) send_rights(h, u, *u.room);
    return true;
}

bool on_group_membership_accept(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    Group* g = h.groups.find(id);
    // Arcturus lets the one who asked accept themselves too: here only those who manage the group do.
    if (!g || !manages(*g, *c.user)) return true;
    User* target = h.users.find_by_id(user_id);
    if (!target) return true;
    if (g->has_member(user_id)) return send(c, GroupIntsComposer{out::GUILD_MEMBER_MGMT_FAILED, g->id, ACCEPT_ALREADY_ACCEPTED});
    if (!g->member(user_id)) return send(c, GroupIntsComposer{out::GUILD_MEMBER_MGMT_FAILED, g->id, ACCEPT_NO_LONGER_MEMBER});
    if (groups_of(*target).ids.size() >= MAX_GROUPS_JOINED)
        return send(c, GroupIntsComposer{out::GROUP_JOIN_FAILED, JOIN_MEMBER_LIMIT});
    set_member(h, *g, user_id, GroupRank::Member, now_s());
    send(c, GroupIntsComposer{out::GROUP_MEMBERS_REFRESH, g->id, 0});
    if (in_group_room(*target, *g)) {
        send_information(h, *target, *g);
        send_rights(h, *target, *target->room);
    }
    return true;
}

bool on_group_membership_decline(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    Group* g = h.groups.find(id);
    if (!g || (user_id != c.user->id && !manages(*g, *c.user))) return true;
    // Only a request: Arcturus's removes whoever it is, members too, without what removing a member does.
    const GroupMember* m = g->member(user_id);
    if (m && m->rank == GroupRank::Requested) remove_member(h, *g, user_id);
    auto [first, total] = members_page(h, *g, 0, 0, "");
    send(c, GroupMembersComposer{*g, std::move(first), total, true, 0, 0, ""});
    send(c, GroupIntsComposer{out::GROUP_MEMBERS_REFRESH, g->id, 0});
    if (User* target = h.users.find_by_id(user_id); target && in_group_room(*target, *g)) send_information(h, *target, *g);
    return true;
}

bool on_group_remove_member(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    Group* g = h.groups.find(id);
    if (!g || !g->member(u.id) || user_id == g->owner_id) return true;
    if (user_id != u.id && !manages(*g, u)) return true;
    User* target = h.users.find_by_id(user_id);
    const bool wore_it = target && target->favourite_group == g;
    remove_member(h, *g, user_id);
    if (user_id != u.id) send(c, GroupIntsComposer{out::GROUP_MEMBERS_REFRESH, g->id, 0});
    if (target) {
        // Arcturus clears the badge shown on them whichever group they wore: here only when it was this one.
        if (wore_it) show_favourite(*target);
        if (in_group_room(*target, *g)) send_rights(h, *target, *target->room);
        send_information(h, *target, *g);
    }
    if (const Room* room = h.rooms.find(g->room_id); room && room->group == g) eject_user_furni(h, user_id);
    return true;
}

bool on_group_confirm_remove_member(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    const Group* g = h.groups.find(id);
    if (!g || (user_id != c.user->id && !manages(*g, *c.user))) return true;
    const Room* room = h.rooms.find(g->room_id);
    const int32_t furniture = room ? int32_t(std::ranges::count(room->items, user_id, &RoomItem::owner_id)) : 0;
    return send(c, GroupIntsComposer{out::GROUP_CONFIRM_MEMBER_REMOVE, user_id, furniture});
}

namespace {

// GuildSetAdminEvent and GuildRemoveAdminEvent: from one rank to the other, for one who has the first (Arcturus's sets it whatever
// they were, one who only asked to join included).
bool change_admin(Hotel& h, Connection& c, Reader& r, GroupRank from, GroupRank to) {
    const int32_t id = r.i32();
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    Group* g = h.groups.find(id);
    if (!g || !runs(*g, *c.user)) return true;
    const GroupMember* m = g->member(user_id);
    if (!m || m->rank != from) return true;
    set_member(h, *g, user_id, to, now_s());
    if (User* target = h.users.find_by_id(user_id)) {
        if (to == GroupRank::Member) send_information(h, *target, *g);
        if (in_group_room(*target, *g)) send_rights(h, *target, *target->room);
    }
    return send(c, GroupMemberUpdateComposer{g->id, shown(h, *g->member(user_id))});
}

}  // namespace

bool on_group_admin_give(Hotel& h, Connection& c, Reader& r) { return change_admin(h, c, r, GroupRank::Member, GroupRank::Admin); }
bool on_group_admin_take(Hotel& h, Connection& c, Reader& r) { return change_admin(h, c, r, GroupRank::Admin, GroupRank::Member); }

bool on_group_favorite(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    const Group* g = h.groups.find(id);
    if (!g || !g->has_member(u.id)) return true;
    set_favourite(h, u, g);
    show_favourite(u);
    return send_profile(h, c, u);
}

bool on_group_unfavorite(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    const Group* g = h.groups.find(id);
    if (!g || !g->has_member(u.id)) return true;
    // Arcturus takes off whichever badge they wear: here only this group's.
    if (u.favourite_group == g) {
        set_favourite(h, u, nullptr);
        show_favourite(u);
    }
    return send_profile(h, c, u);
}

bool on_group_buy(Hotel& h, Connection& c, Reader& r) {
    const std::string_view name = r.str();
    const std::string_view description = r.str();
    const int32_t room_id = r.i32();
    const int32_t colour_one = r.i32();
    const int32_t colour_two = r.i32();
    std::string badge = read_badge(r);
    if (!r.ok()) return false;
    User& u = *c.user;
    if (text::chars(name) > GROUP_NAME_MAX_CHARS || text::chars(description) > GROUP_DESCRIPTION_MAX_CHARS) return true;
    const int64_t now = now_s();
    if (!u.inventory.club.active(now)) return send(c, GroupIntsComposer{out::GUILD_EDIT_FAILED, EDIT_CLUB_REQUIRED});
    const bool free = allowed(u.rank().infinite_credits, false);
    if (!free && u.credits() < GROUP_PRICE) return send(c, AlertPurchaseFailedComposer{AlertPurchaseFailedComposer::SERVER_ERROR});
    // Arcturus takes the credits here, before it looks at the room: here only for a group it makes.
    Room* room = h.rooms.find_active(room_id);
    if (!room) return true;
    if (room->group) return send(c, GroupIntsComposer{out::GUILD_EDIT_FAILED, EDIT_ROOM_IN_USE});
    if (room->owner_id != u.id) return true;  // Arcturus warns of a scripter
    if (!free) {
        u.set_credits(u.credits() - GROUP_PRICE);
        send(c, UserCreditsComposer{u});
    }
    Group& g = create_group(h, u, *room, name, description, std::move(badge), colour_one, colour_two);
    remove_all_rights(h, *room);
    send(c, PurchaseOKNothingComposer{});
    send(c, GroupIntsComposer{out::GROUP_PURCHASED, room->id, g.id});
    for (RoomUnit& unit : room->users()) send_information(h, *unit.user, g);
    refresh_in_room(h, g);
    return true;
}

bool on_group_buy_data(Hotel& h, Connection& c, Reader&) {
    std::vector<RoomForGroup> rooms;
    for (const Room& room : h.rooms.all())  // by id: oldest first
        if (room.active && room.owner_id == c.user->id && !room.group) rooms.push_back({room.id, room.name});
    return send(c, GroupBuyDataComposer{std::move(rooms)});
}

bool on_group_settings(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    if (const Group* g = h.groups.find(id)) send(c, GroupSettingsComposer{*g, room_name(h, *g)});
    return true;
}

bool on_group_save_information(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const std::string_view name = r.str();
    const std::string_view description = r.str();
    if (!r.ok()) return false;
    Group* g = h.groups.find(id);
    if (!g || !runs(*g, *c.user)) return true;
    if (g->name == name && g->description == description) return true;
    if (text::chars(name) > GROUP_NAME_MAX_CHARS || text::chars(description) > GROUP_DESCRIPTION_MAX_CHARS) return true;
    g->name = name;
    g->description = description;
    h.groups.changed(*g);
    refresh_in_room(h, *g);
    return true;
}

bool on_group_save_badge(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    std::string badge = read_badge(r);
    if (!r.ok()) return false;
    Group* g = h.groups.find(id);
    if (!g || !runs(*g, *c.user) || !h.rooms.find_active(g->room_id)) return true;
    if (text::iequals(g->badge, badge)) return true;
    g->badge = std::move(badge);
    h.groups.changed(*g);
    refresh_in_room(h, *g);
    return true;
}

bool on_group_save_colors(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t colour_one = r.i32();
    const int32_t colour_two = r.i32();
    if (!r.ok()) return false;
    Group* g = h.groups.find(id);
    if (!g || !runs(*g, *c.user) || (g->colour_one == colour_one && g->colour_two == colour_two)) return true;
    g->colour_one = colour_one;
    g->colour_two = colour_two;
    h.groups.changed(*g);
    refresh_in_room(h, *g);  // and its furniture in the room, which shows the colours: there is no group furniture yet
    return true;
}

bool on_group_save_preferences(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t state = r.i32();
    const bool rights = r.i32() == 0;
    if (!r.ok()) return false;
    Group* g = h.groups.find(id);
    if (!g || !runs(*g, *c.user)) return true;
    g->state = state >= 0 && state <= int32_t(GroupState::LargeClosed) ? GroupState(state) : GroupState::Open;
    g->rights = rights;
    h.groups.changed(*g);
    refresh_in_room(h, *g);
    return true;
}

bool on_group_delete(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    Group* g = h.groups.find(id);
    if (!g || !runs(*g, *c.user)) return true;
    // Those wearing its badge are seen without it (Arcturus clears it on every member in a room, whatever they wear).
    std::vector<User*> wearing;
    for (const GroupMember& m : g->members)
        if (User* u = h.users.find_by_id(m.user_id); u && u->favourite_group == g) wearing.push_back(u);
    Room* room = h.rooms.find(g->room_id);
    delete_group(h, *g);
    for (User* u : wearing) show_favourite(*u);
    if (room) {
        send_room(*room, GroupIntsComposer{out::GROUP_DEACTIVATED, id});
        if (c.user->room == room) send(c, RoomDataComposer{*room, *c.user, false, false});
        // Its members' rights in the room were the group's, and go with it (Arcturus leaves them until they leave).
        refresh_rights(h, *room, true);
    }
    return true;
}

bool on_group_badge_parts(Hotel& h, Connection& c, Reader&) {
    send_badge_parts(h, *c.user);
    return true;
}

bool on_guild_memberships(Hotel& h, Connection& c, Reader&) {
    User& u = *c.user;
    std::vector<GroupListed> listed;
    for (const int32_t id : groups_of(u).ids)
        if (const Group* g = h.groups.find(id); g && g->has_member(u.id))
            listed.push_back(
                {g, h.groups.colours.symbol(g->colour_one), h.groups.colours.background(g->colour_two), u.favourite_group == g});
    return send(c, GuildMembershipsComposer{std::move(listed)});
}

bool on_group_furni_info(Hotel& h, Connection& c, Reader& r) {
    const int32_t item_id = r.i32();
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const Room* room = c.user->room;
    const Group* g = h.groups.find(id);
    if (!room || !g || std::ranges::find(room->items, item_id, &RoomItem::id) == room->items.end()) return true;
    return send(c, GroupFurniInfoComposer{item_id, *g, g->member(c.user->id) != nullptr});
}

}  // namespace hotel
