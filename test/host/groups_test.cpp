// host_test: link hotel_core, own redis
// Host tests for groups (hotel/groups): who is in one as membership.hpp keeps it, its saved record, buying one, joining and the
// requests, the members list, a group's rights and badges in its room, the profile's groups, the badge editor's parts and colours
// from fake_redis.hpp's Redis, and a removed user's or room's groups. Run with scripts/host_test.sh.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "cJSON.h"
#include "fake_redis.hpp"
#include "helpers.hpp"
#include "hotel/groups/composers.hpp"
#include "hotel/groups/membership.hpp"
#include "hotel/groups/record.hpp"
#include "hotel/persist/persist.hpp"
#include "hotel/rooms/models.hpp"
#include "hotel/rooms/rights.hpp"
#include "hotel/groups/group.hpp"

namespace {

namespace in = hotel::packets::in;
using hotel::Group;
using hotel::GroupRank;
using hotel::User;

void send_from(int fd, uint16_t header, const std::vector<uint8_t>& body) {
    fake::sent.clear();
    fake::now_us += core::US_PER_S;  // each packet a new try: past any packet's limit (Router::limit)
    CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
    fake::run_posted();
}

std::vector<uint8_t> ints(std::initializer_list<int32_t> v) {
    std::vector<uint8_t> b;
    for (int32_t x : v) put_i32(b, x);
    return b;
}

User* online(int fd, const char* name) {
    CHECK(login(fd, token_for(name)));
    fake::run_posted();
    fake_redis::answer_all(false);  // what logging in asked
    User* u = g_hotel.users.find_by_username(name);
    CHECK(u != nullptr);
    if (u) u->nux = false;  // no tour
    return u;
}

hotel::Room* room_of(User& owner, const char* name) {
    static auto model = [] {
        auto m = hotel::RoomModel::parse("group_model", "1|0|2|0|x0x\r\n000\r\n000");
        hotel::cache_room_model(m);
        return m;
    }();
    CHECK(model != nullptr);
    hotel::Room* r = g_hotel.rooms.create(owner.id, owner.username(), name, "", "group_model", 1, 25, 0);
    CHECK(r != nullptr);
    if (r) r->active = true;
    return r;
}

void enter(int fd, const hotel::Room& room) {
    std::vector<uint8_t> b = ints({room.id});
    put_str(b, "");
    send_from(fd, in::ROOM_ENTER, b);
    send_from(fd, in::ROOM_ENTRY_DATA, {});
}

// GroupInformation's fields up to the membership: [id, state, members, status], and the name.
struct Info {
    int32_t id = -1, state = -1, status = -1, members = -1;
    std::string name;
    bool admin = false;
    int32_t requests = -1;
};
Info info_sent_to(int fd) {
    Info i;
    const fake::Sent* s = sent_with(fd, out::GROUP_INFORMATION);
    if (!s) return i;
    BodyReader r{s->bytes};
    i.id = r.i32();
    r.boolean();
    i.state = r.i32();
    i.name = r.str();
    r.str(), r.str(), r.i32(), r.str();  // description, badge, room, room name
    i.status = r.i32();
    i.members = r.i32();
    r.boolean(), r.str();  // favourite, created
    i.admin = r.boolean();
    CHECK(r.boolean() == i.admin);
    r.str(), r.boolean(), r.boolean();  // owner, new window, rights
    i.requests = r.i32();
    CHECK(r.at_end());  // Nitro reads no more: no forum flag
    return i;
}

void ask_info(int fd, int32_t id) {
    auto b = ints({id});
    b.push_back(0);
    send_from(fd, in::GROUP_INFORMATION, b);
}

// The ids GroupMembers lists, and its total.
std::pair<std::vector<int32_t>, int32_t> members_sent_to(int fd) {
    const fake::Sent* s = sent_with(fd, out::GROUP_MEMBERS);
    if (!s) return {{}, -1};
    BodyReader r{s->bytes};
    r.i32(), r.str(), r.i32(), r.str();
    const int32_t total = r.i32();
    std::vector<int32_t> ids;
    for (int32_t n = r.i32(); n > 0 && r.ok; n--) {
        r.i32();
        ids.push_back(r.i32());
        r.str(), r.str(), r.str();
    }
    r.boolean(), r.i32(), r.i32(), r.i32(), r.str();
    CHECK(r.at_end());
    return {ids, total};
}

void ask_members(int fd, int32_t id, int32_t level, std::string_view query = "") {
    auto b = ints({id, 0});
    put_str(b, query);
    put_i32(b, level);
    send_from(fd, in::GROUP_MEMBERS, b);
}

int32_t rights_sent_to(int fd) {
    const fake::Sent* s = sent_with(fd, out::ROOM_RIGHTS);
    return s ? BodyReader{s->bytes}.i32() : -1;
}

void membership() {
    begin();
    User* ann = online(80, "ann");
    User* ben = online(81, "ben");
    if (!ann || !ben) return end({80, 81});
    hotel::Room* room = room_of(*ann, "Ann's HQ");
    if (!room) return end({80, 81});
    room->rights.push_back(ben->id);

    Group& g = hotel::create_group(g_hotel, *ann, *room, "Chess", "we play", "b05034", 1, 2);
    CHECK(room->group == &g && g.owner_id == ann->id && g.has_admin(ann->id) && g.member_count() == 1);
    CHECK(groups_of(*ann).ids == std::vector<int32_t>{g.id});
    CHECK(room->rights.size() == 1);  // its rights are the buyer's to take

    hotel::set_member(g_hotel, g, ben->id, GroupRank::Requested, 10);
    CHECK(!g.has_member(ben->id) && g.request_count() == 1 && groups_of(*ben).ids == std::vector<int32_t>{g.id});
    hotel::set_favourite(g_hotel, *ben, &g);
    CHECK(ben->favourite_group == nullptr);  // only a group one is in
    hotel::set_member(g_hotel, g, ben->id, GroupRank::Member, 20);
    CHECK(g.has_member(ben->id) && g.member(ben->id)->since_s == 20 && g.request_count() == 0);
    hotel::set_favourite(g_hotel, *ben, &g);
    CHECK(ben->favourite_group == &g);
    hotel::set_member(g_hotel, g, ann->id, GroupRank::Member, 30);
    CHECK(g.member(ann->id)->rank == GroupRank::Owner);  // the owner keeps their rank
    CHECK(hotel::group_rights_level(g, ben->id) == hotel::RIGHTS_NONE);
    g.rights = true;
    CHECK(hotel::group_rights_level(g, ben->id) == hotel::RIGHTS_GROUP_RIGHTS);
    CHECK(hotel::group_rights_level(g, ann->id) == hotel::RIGHTS_GROUP_ADMIN);

    // Saved and loaded back: the same group, its members and who wears it.
    cJSON* o = cJSON_CreateObject();
    hotel::group_to_record(g_hotel, g, o);
    Group* copy = g_hotel.groups.restore(g_hotel.groups.next_id());
    CHECK(copy != nullptr);
    if (copy) {
        ben->favourite_group = nullptr;
        hotel::group_from_record(g_hotel, o, *copy);
        CHECK(copy->name == "Chess" && copy->description == "we play" && copy->badge == "b05034" && copy->rights);
        CHECK(copy->colour_one == 1 && copy->colour_two == 2 && copy->members.size() == 2 && copy->has_member(ben->id));
        CHECK(ben->favourite_group == copy && room->group == copy);
        CHECK(std::ranges::count(groups_of(*ben).ids, copy->id) == 1);
        hotel::delete_group(g_hotel, *copy);
        CHECK(!g_hotel.groups.find(g.id + 1) && ben->favourite_group == nullptr && !room->group);
    }
    cJSON_Delete(o);
    room->group = &g;

    hotel::remove_member(g_hotel, g, ann->id);  // never the owner
    CHECK(g.has_member(ann->id));
    hotel::set_favourite(g_hotel, *ben, &g);
    hotel::remove_member(g_hotel, g, ben->id);
    CHECK(!g.member(ben->id) && groups_of(*ben).ids.empty() && !ben->favourite_group);
    const int32_t id = g.id;
    hotel::delete_group(g_hotel, g);
    CHECK(!g_hotel.groups.find(id) && !room->group && groups_of(*ann).ids.empty());
    g_hotel.rooms.remove(room->id);
    end({80, 81});
}

void buying_and_joining() {
    begin();
    User* cid = online(82, "cid");
    User* dot = online(83, "dot");
    User* eve = online(84, "eve");
    if (!cid || !dot || !eve) return end({82, 83, 84});
    hotel::Room* room = room_of(*cid, "Cid's");
    if (!room) return end({82, 83, 84});
    cid->set_credits(25);
    const auto buy = [&](int32_t room_id) {
        std::vector<uint8_t> b;
        put_str(b, "Club");
        put_str(b, "for us");
        put_i32(b, room_id);
        for (int32_t v : {3, 4, 6, 1, 1, 0, 2, 3, 4}) put_i32(b, v);  // colours, then 6 ints: a base and a symbol
        send_from(82, in::GROUP_BUY, b);
    };
    buy(room->id);
    CHECK(sent_with(82, out::GUILD_EDIT_FAILED) && !room->group && cid->credits() == 25);  // no club
    cid->inventory.club.add(86400, fake::now_us / core::US_PER_S);
    buy(room->id + 1000);
    CHECK(fake::sent.empty() && cid->credits() == 25);  // no such room: nothing, and nothing paid
    buy(room->id);
    CHECK(room->group && cid->credits() == 25 - hotel::GROUP_PRICE);
    if (!room->group) return end({82, 83, 84});
    const int32_t id = room->group->id;
    if (const fake::Sent* s = sent_with(82, out::GROUP_PURCHASED)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == room->id && r.i32() == id && r.at_end());
    }
    const hotel::Group* made = hotel::group_of(room->group);
    CHECK(made->badge == "b001010s002034" && made->colour_one == 3 && made->colour_two == 4);
    if (const fake::Sent* s = sent_with(82, out::PURCHASE_OK)) {  // as Nitro reads an offer: nothing left over
        BodyReader r{s->bytes};
        r.i32(), r.str(), r.boolean(), r.i32(), r.i32(), r.i32(), r.boolean();
        CHECK(r.i32() == 1 && r.str() == "s");
        r.i32(), r.str(), r.i32();
        CHECK(!r.boolean());
        r.i32(), r.boolean();
        CHECK(r.at_end());
    }
    buy(room->id);
    CHECK(sent_with(82, out::GUILD_EDIT_FAILED) && cid->credits() == 25 - hotel::GROUP_PRICE);  // the room has one

    // An open group: in at once. An exclusive one: a request, which an admin accepts.
    send_from(83, in::GROUP_JOIN, ints({id}));
    Info i = info_sent_to(83);
    CHECK(i.id == id && i.status == 1 && i.members == 2 && !i.admin && i.requests == 0);
    Group* g = g_hotel.groups.find(id);
    send_from(82, in::GROUP_SAVE_PREFERENCES, ints({id, 1, 0}));
    CHECK(g->state == hotel::GroupState::Exclusive && g->rights);
    send_from(84, in::GROUP_JOIN, ints({id}));
    i = info_sent_to(84);
    CHECK(i.status == 2 && i.members == 2);
    send_from(84, in::GROUP_MEMBERSHIP_ACCEPT, ints({id, eve->id}));
    CHECK(!g->has_member(eve->id));  // not by the one who asked
    ask_info(82, id);
    i = info_sent_to(82);
    CHECK(i.admin && i.requests == 1);

    // The members list: by level, and by name.
    ask_members(82, id, 0);
    auto [ids, total] = members_sent_to(82);
    CHECK(total == 2 && ids == (std::vector<int32_t>{cid->id, dot->id}));
    ask_members(82, id, 2);
    CHECK(members_sent_to(82).first == std::vector<int32_t>{eve->id});
    ask_members(82, id, 0, "DO");
    CHECK(members_sent_to(82).first == std::vector<int32_t>{dot->id});
    send_from(82, in::GROUP_MEMBERSHIP_ACCEPT, ints({id, eve->id}));
    CHECK(g->has_member(eve->id) && sent_with(82, out::GROUP_MEMBERS_REFRESH));
    send_from(82, in::GROUP_MEMBERSHIP_ACCEPT, ints({id, eve->id}));
    CHECK(sent_with(82, out::GUILD_MEMBER_MGMT_FAILED));

    // Admins, and leaving: never the owner.
    send_from(82, in::GROUP_ADMIN_GIVE, ints({id, dot->id}));
    CHECK(g->member(dot->id)->rank == GroupRank::Admin && sent_with(82, out::GROUP_MEMBER_UPDATE));
    ask_members(82, id, 1);
    CHECK(members_sent_to(82).first == (std::vector<int32_t>{cid->id, dot->id}));
    send_from(82, in::GROUP_ADMIN_TAKE, ints({id, dot->id}));
    CHECK(g->member(dot->id)->rank == GroupRank::Member);
    send_from(83, in::GROUP_REMOVE_MEMBER, ints({id, cid->id}));
    CHECK(g->has_member(cid->id));
    send_from(84, in::GROUP_REMOVE_MEMBER, ints({id, eve->id}));
    CHECK(!g->member(eve->id) && info_sent_to(84).status == 0);

    // The groups one is in.
    send_from(83, in::GUILD_MEMBERSHIPS, {});
    if (const fake::Sent* s = sent_with(83, out::GUILD_MEMBERSHIPS)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.i32() == id && r.str() == "Club");
    }
    send_from(84, in::GUILD_MEMBERSHIPS, {});
    if (const fake::Sent* s = sent_with(84, out::GUILD_MEMBERSHIPS)) CHECK(BodyReader{s->bytes}.i32() == 0);

    // The owner deletes it.
    send_from(83, in::GROUP_DELETE, ints({id}));
    CHECK(g_hotel.groups.find(id));
    send_from(82, in::GROUP_DELETE, ints({id}));
    CHECK(!g_hotel.groups.find(id) && !room->group && groups_of(*dot).ids.empty());
    g_hotel.rooms.remove(room->id);
    end({82, 83, 84});
}

void in_the_room() {
    begin();
    User* fay = online(85, "fay");
    User* gus = online(86, "gus");
    if (!fay || !gus) return end({85, 86});
    hotel::Room* room = room_of(*fay, "Fay's");
    if (!room) return end({85, 86});
    Group& g = hotel::create_group(g_hotel, *fay, *room, "Band", "", "b05034", 1, 1);
    hotel::set_member(g_hotel, g, gus->id, GroupRank::Member, 0);
    hotel::set_favourite(g_hotel, *gus, &g);

    enter(85, *room);
    enter(86, *room);
    CHECK(rights_sent_to(86) == hotel::RIGHTS_NONE);
    // The badges worn in the room, after entering; the room's data shows its group, and that gus is in it.
    if (const fake::Sent* s = sent_with(86, out::ROOM_USERS_GUILD_BADGES)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.i32() == g.id && r.str() == "b05034" && r.at_end());
    }
    if (const fake::Sent* s = sent_with(86, out::ROOM_DATA)) {
        BodyReader r{s->bytes};
        r.boolean(), r.i32(), r.str(), r.i32(), r.str(), r.i32(), r.i32(), r.i32(), r.str(), r.i32(), r.i32(), r.i32(), r.i32();
        for (int32_t n = r.i32(); n > 0 && r.ok; n--) r.str();
        CHECK(r.i32() == (2 | 8) && r.i32() == g.id && r.str() == "Band" && r.str() == "b05034");
        CHECK(!r.boolean() && !r.boolean() && r.boolean());  // forward, staff pick, a member
    }
    // Members may decorate: they get the group's level.
    send_from(85, in::GROUP_SAVE_PREFERENCES, ints({g.id, 0, 0}));
    CHECK(rights_sent_to(86) == hotel::RIGHTS_GROUP_RIGHTS && hotel::has_rights(*room, *gus));
    CHECK(sent_with(85, out::ROOM_RIGHTS) == nullptr);  // not the room's owner
    send_from(85, in::GROUP_ADMIN_GIVE, ints({g.id, gus->id}));
    CHECK(rights_sent_to(86) == hotel::RIGHTS_GROUP_ADMIN);

    // Taking off the badge tells the room.
    send_from(86, in::GROUP_UNFAVORITE, ints({g.id}));
    CHECK(!gus->favourite_group && sent_with(85, out::FAVORITE_MEMBERSHIP_UPDATE) && sent_with(86, out::USER_PROFILE));
    send_from(86, in::GROUP_FAVORITE, ints({g.id}));
    CHECK(gus->favourite_group == &g && sent_with(85, out::ROOM_USERS_GUILD_BADGES));
    if (const fake::Sent* s = sent_with(86, out::USER_PROFILE)) {
        BodyReader r{s->bytes};
        r.i32(), r.str(), r.str(), r.str(), r.str(), r.i32(), r.i32(), r.boolean(), r.boolean(), r.boolean();
        CHECK(r.i32() == 1 && r.i32() == g.id && r.str() == "Band");
        r.str(), r.str(), r.str();
        CHECK(r.boolean() && r.i32() == fay->id && !r.boolean());  // gus's favourite, fay's group
        r.i32(), r.boolean();
        CHECK(r.at_end());
    }

    // Deleted: the room hears it, and its members' rights are the room's again.
    send_from(85, in::GROUP_DELETE, ints({g.id}));
    CHECK(sent_with(86, out::GROUP_DEACTIVATED) && rights_sent_to(86) == hotel::RIGHTS_NONE && !gus->favourite_group);
    end({85, 86});
    g_hotel.rooms.remove(room->id);
}

void parts_and_colours() {
    begin();
    User* hal = online(87, "hal");
    if (!hal) return end({87});
    fake_redis::hashes["group_parts:base"] = {{"2", "base_2.gif|base_2b.gif"}, {"10", "base_10.gif|"}};
    fake_redis::hashes["group_parts:symbol"] = {{"1", "symbol_1.gif|"}};
    fake_redis::hashes["group_parts:base_color"] = {{"1", "ffd601|"}};
    fake_redis::hashes["group_parts:symbol_color"] = {{"1", "ffffff|"}, {"3", "aaaaaa|"}};
    fake_redis::hashes["group_parts:background_color"] = {{"4", "bbbbbb|"}};
    send_from(87, in::GROUP_BADGE_PARTS, {});
    CHECK(fake::sent.empty() && fake_redis::queries.size() == 1);
    fake_redis::answer();
    if (const fake::Sent* s = sent_with(87, out::GROUP_PARTS)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 2 && r.i32() == 2 && r.str() == "base_2.gif" && r.str() == "base_2b.gif");  // by id
        CHECK(r.i32() == 10 && r.str() == "base_10.gif" && r.str() == "");
        CHECK(r.i32() == 1 && r.i32() == 1 && r.str() == "symbol_1.gif" && r.str() == "");
        CHECK(r.i32() == 1 && r.i32() == 1 && r.str() == "ffd601");
        CHECK(r.i32() == 2 && r.i32() == 1 && r.str() == "ffffff" && r.i32() == 3 && r.str() == "aaaaaa");
        CHECK(r.i32() == 1 && r.i32() == 4 && r.str() == "bbbbbb" && r.at_end());
    }

    // The colours come once there is a group, for the list of one's groups.
    hotel::Room* room = room_of(*hal, "Hal's");
    if (!room) return end({87});
    CHECK(!g_hotel.groups.colours.loaded());
    Group& g = hotel::create_group(g_hotel, *hal, *room, "Hal's", "", "b05034", 3, 4);
    CHECK(fake_redis::queries.size() == 1);
    fake_redis::answer();
    CHECK(g_hotel.groups.colours.loaded() && g_hotel.groups.colours.symbol(3) == "aaaaaa");
    send_from(87, in::GUILD_MEMBERSHIPS, {});
    if (const fake::Sent* s = sent_with(87, out::GUILD_MEMBERSHIPS)) {
        BodyReader r{s->bytes};
        CHECK(r.i32() == 1 && r.i32() == g.id && r.str() == "Hal's" && r.str() == "b05034" && r.str() == "aaaaaa" && r.str() == "bbbbbb");
    }
    // The editor gets the badge back by its parts: five, the rest 0, from a code of 2-digit parts.
    const auto parts = hotel::badge_parts("b05034s09114s001010");
    CHECK(parts.size() == 3 && parts[0].part == 5 && parts[0].colour == 3 && parts[0].position == 4);
    CHECK(parts[1].part == 9 && parts[1].colour == 11 && parts[1].position == 4);
    CHECK(parts[2].part == 1 && parts[2].colour == 1 && parts[2].position == 0);
    hotel::delete_group(g_hotel, g);
    g_hotel.rooms.remove(room->id);
    end({87});
}

void removed_users_and_rooms() {
    begin();
    User* ida = online(88, "ida");
    User* jon = online(89, "jon");
    if (!ida || !jon) return end({88, 89});
    hotel::Room* room = room_of(*ida, "Ida's");
    hotel::Room* other = room_of(*jon, "Jon's");
    if (!room || !other) return end({88, 89});
    Group& mine = hotel::create_group(g_hotel, *ida, *room, "Ida's", "", "", 1, 1);
    Group& theirs = hotel::create_group(g_hotel, *jon, *other, "Jon's", "", "", 1, 1);
    hotel::set_member(g_hotel, theirs, ida->id, GroupRank::Member, 0);
    const int32_t mine_id = mine.id, theirs_id = theirs.id, other_id = other->id, ida_id = ida->id;
    end({88, 89});
    CHECK(hotel::remove_user(g_hotel, ida->ref()));
    CHECK(!g_hotel.groups.find(mine_id));  // the one she owned: gone
    Group* left = g_hotel.groups.find(theirs_id);
    CHECK(left && !left->member(ida_id) && left->members.size() == 1);
    // A room removed takes its group.
    CHECK(g_hotel.rooms.remove(other_id));
    CHECK(!g_hotel.groups.find(theirs_id) && groups_of(*jon).ids.empty());
}

}  // namespace

int main() {
    return run_tests({{"membership", membership},
                      {"buying_and_joining", buying_and_joining},
                      {"in_the_room", in_the_room},
                      {"parts_and_colours", parts_and_colours},
                      {"removed_users_and_rooms", removed_users_and_rooms}});
}
