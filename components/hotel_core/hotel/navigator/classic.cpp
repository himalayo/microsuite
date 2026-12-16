#include "hotel/navigator/classic.hpp"

#include <algorithm>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/clock.hpp"
#include "core/config.hpp"
#include "hotel/common/text.hpp"
#include "hotel/navigator/composers.hpp"
#include "hotel/navigator/state.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

constexpr int64_t VISIT_DAYS_S = 3 * 24 * 60 * 60;  // Arcturus's getRoomsVisited: the last 259200 seconds
constexpr size_t TEXT_SEARCH_MAX = 25;              // its offline rooms by name, LIMIT 25
constexpr size_t RIGHTS_ROOMS_MAX = 30;             // getRoomsWithRights, LIMIT 30
constexpr int32_t NOOB_LOBBY = 3;                   // the base data's hotel.room.nooblobby

using Rooms = std::vector<const Room*>;

// Arcturus's Collections.sort(rooms): Room.compareTo, more users first, then the lower id.
void sort_rooms(Rooms& rooms) { std::ranges::stable_sort(rooms, navigator_order); }

// [int32 2][str ""][int32 n](room)*[bool true] then the ad Nitro reads after it (Arcturus's PrivateRoomsComposer, its fixed ad
// included).
class PrivateRoomsComposer : public Composer {
public:
    explicit PrivateRoomsComposer(std::span<const Room* const> rooms) : Composer(packets::out::GUEST_ROOM_SEARCH_RESULT), rooms_(rooms) {}
protected:
    void body(Writer& w) const override {
        w.i32(2).str("").i32(int32_t(rooms_.size()));
        for (const Room* r : rooms_) detail::write_room(w, *r);
        w.boolean(true).i32(0).str("A").str("B").i32(1).str("C").str("D").i32(1).i32(1).i32(1).str("E");
    }
private:
    std::span<const Room* const> rooms_;
};

// [int32 n]([str tag][int32 rank])*: Arcturus's TagsComposer, ranked from 1 in order.
class TagsComposer : public Composer {
public:
    explicit TagsComposer(const std::set<std::string>& tags) : Composer(packets::out::POPULAR_ROOM_TAGS), tags_(tags) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(tags_.size()));
        int32_t rank = 1;
        for (const std::string& t : tags_) w.str(t).i32(rank++);
    }
private:
    const std::set<std::string>& tags_;
};

// [bool true][int32 n]([int32 id][str name][bool true])*: Arcturus's PromoteOwnRoomsListComposer.
class PromotableRoomsComposer : public Composer {
public:
    explicit PromotableRoomsComposer(std::span<const Room* const> rooms) : Composer(packets::out::ROOM_AD_PURCHASE_INFO), rooms_(rooms) {}
protected:
    void body(Writer& w) const override {
        w.boolean(true).i32(int32_t(rooms_.size()));
        for (const Room* r : rooms_) w.i32(r->id).str(r->name).boolean(true);
    }
private:
    std::span<const Room* const> rooms_;
};

// [int32 room][bool favourite]: Arcturus's FavoriteRoomChangedComposer.
class FavouriteChangedComposer : public Composer {
public:
    FavouriteChangedComposer(int32_t room_id, bool favourite) : Composer(packets::out::FAVOURITE_CHANGED), room_(room_id), favourite_(favourite) {}
protected:
    void body(Writer& w) const override { w.i32(room_).boolean(favourite_); }
private:
    int32_t room_;
    bool favourite_;
};

// getRoomsForHabbo(habbo): the active rooms the user owns, newest first.
Rooms owned_by(Hotel& h, int32_t owner_id) {
    Rooms out;
    for (const Room& r : h.rooms.all())
        if (r.active && r.owner_id == owner_id) out.push_back(&r);
    std::ranges::sort(out, [](const Room* a, const Room* b) { return a->id > b->id; });
    return out;
}

// getRoomsWithRights: every room the user has rights in, newest first, at most RIGHTS_ROOMS_MAX (read from the database there, so
// not only the active).
Rooms with_rights(Hotel& h, const User& u) {
    Rooms out;
    for (const Room& r : h.rooms.all())
        if (std::ranges::find(r.rights, u.id) != r.rights.end()) out.push_back(&r);
    std::ranges::sort(out, [](const Room* a, const Room* b) { return a->id > b->id; });
    if (out.size() > RIGHTS_ROOMS_MAX) out.resize(RIGHTS_ROOMS_MAX);
    return out;
}

// The online friends, as Arcturus's friend list with each one's online flag.
std::vector<User*> online_friends(Hotel& h, const User& u) {
    std::vector<User*> out;
    for (const FriendRef f : h.friends.friends_of(u.id))
        if (User* friend_user = h.users.find_by_id(f.id()); friend_user && friend_user->online()) out.push_back(friend_user);
    std::ranges::sort(out, [](const User* a, const User* b) { return a->id < b->id; });
    return out;
}

// getRoomsVisited(habbo, false, 25): rooms of others entered in the last three days.
Rooms visited(Hotel& h, const User& u) {
    const int64_t since = core::now_us() / core::US_PER_S - VISIT_DAYS_S;
    Rooms out;
    for (auto it = u.room_visits.rbegin(); it != u.room_visits.rend(); ++it) {
        Room* r = h.rooms.find(it->room_id);
        if (!r || it->at_s < since || r->owner_id == u.id) continue;
        r->active = true;  // Arcturus loads each it lists
        out.push_back(r);
    }
    sort_rooms(out);
    return out;
}

// getRoomsWithName: the active rooms whose name has the text (any case), and, while fewer than 25, up to 25 others, newest first,
// which that loads.
Rooms named(Hotel& h, std::string_view text) {
    Rooms out;
    for (const Room& r : h.rooms.all())
        if (r.active && text::icontains(r.name, text)) out.push_back(&r);
    if (out.size() < TEXT_SEARCH_MAX) {
        std::vector<Room*> offline;
        for (Room& r : h.rooms.all())
            if (!r.active && text::icontains(r.name, text)) offline.push_back(&r);
        std::ranges::sort(offline, [](const Room* a, const Room* b) { return a->id > b->id; });
        if (offline.size() > TEXT_SEARCH_MAX) offline.resize(TEXT_SEARCH_MAX);
        for (Room* r : offline) {
            r->active = true;
            out.push_back(r);
        }
    }
    sort_rooms(out);
    return out;
}

// getRoomsForHabbo(name): an online user's active rooms; otherwise their 25 newest, which that loads.
Rooms owned_by_name(Hotel& h, std::string_view name) {
    if (const User* u = h.users.find_by_username(name); u && u->online()) return owned_by(h, u->id);
    std::vector<Room*> rooms;
    for (Room& r : h.rooms.all())
        if (r.owner_name == name) rooms.push_back(&r);  // the database's owner_name = ?, which ignores case
    std::ranges::sort(rooms, [](const Room* a, const Room* b) { return a->id > b->id; });
    if (rooms.size() > TEXT_SEARCH_MAX) rooms.resize(TEXT_SEARCH_MAX);
    Rooms out;
    for (Room* r : rooms) {
        r->active = true;
        out.push_back(r);
    }
    return out;
}

// SearchRoomsEvent: owner:, tag: and group: prefixes, or a room name.
Rooms text_search(Hotel& h, std::string_view query) {
    if (query.starts_with("owner:")) return owned_by_name(h, query.substr(6));
    if (query.starts_with("tag:")) {
        // Arcturus passes the whole query, prefix and all, as the tag, so no room matches unless it has that tag.
        Rooms out;
        for (const Room& r : h.rooms.all())
            if (r.active && std::ranges::any_of(r.tags, [&](const std::string& t) { return text::iequals(t, query); })) out.push_back(&r);
        sort_rooms(out);
        return out;
    }
    if (query.starts_with("group:")) return {};  // no groups yet
    return named(h, query);
}

}  // namespace

bool on_classic_search(Hotel& h, Connection& c, uint16_t header, Reader& r) {
    namespace in = packets::in;
    std::string_view query;
    if (header == in::ROOM_TEXT_SEARCH) {
        query = r.str();
        if (!r.ok()) return false;
    }
    User& u = *c.user;
    Rooms rooms;
    switch (header) {
        case in::MY_ROOMS_SEARCH: rooms = owned_by(h, u.id); break;
        case in::MY_ROOM_RIGHTS_SEARCH: rooms = with_rights(h, u); break;
        case in::MY_FRIENDS_ROOMS_SEARCH:
            for (const User* f : online_friends(h, u))
                for (const Room* room : owned_by(h, f->id)) rooms.push_back(room);
            sort_rooms(rooms);
            break;
        case in::ROOMS_WHERE_MY_FRIENDS_ARE:
            for (const User* f : online_friends(h, u))
                if (f->room) rooms.push_back(f->room);
            sort_rooms(rooms);
            break;
        case in::MY_FAVOURITE_ROOMS_SEARCH:
            for (const int32_t id : navigator_of(u).favorite_rooms) {
                const Room* room = h.rooms.find_active(id);
                if (!room || (room->state == RoomState::Invisible && !has_rights(*room, u))) continue;
                rooms.push_back(room);
            }
            break;
        case in::MY_ROOM_HISTORY_SEARCH: rooms = visited(h, u); break;
        case in::POPULAR_ROOMS_SEARCH:  // getActiveRooms(-1): every active room
            for (const Room& room : h.rooms.all())
                if (room.active) rooms.push_back(&room);
            sort_rooms(rooms);
            break;
        case in::ROOMS_WITH_HIGHEST_SCORE_SEARCH:  // getRoomsByScore: the active rooms, best score first
            for (const Room& room : h.rooms.all())
                if (room.active) rooms.push_back(&room);
            std::ranges::stable_sort(rooms, [](const Room* a, const Room* b) { return a->score > b->score; });
            break;
        case in::ROOM_TEXT_SEARCH: rooms = text_search(h, query); break;
        case in::MY_GUILD_BASES_SEARCH:     // getRoomsInGroup: always empty there
        case in::PROMOTED_ROOMS_SEARCH: break;  // getRoomsPromoted: no promotions here
        default: return true;
    }
    send(c, PrivateRoomsComposer{rooms});
    return true;
}

bool on_add_favourite(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    if (!h.rooms.find_active(id)) return true;
    User& u = *c.user;
    bool added = true;
    if (std::erase(navigator_of(u).favorite_rooms, id) > 0) {
        added = false;
    } else {
        if (navigator_of(u).favorite_rooms.size() >= size_t(core::MAX_FAVORITE_ROOMS)) return true;
        navigator_of(u).favorite_rooms.push_back(id);
    }
    u.mark_saved();
    send(c, FavouriteChangedComposer{id, added});
    return true;
}

bool on_remove_favourite(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    if (!h.rooms.find_active(id)) return true;
    if (std::erase(navigator_of(*c.user).favorite_rooms, id) > 0) c.user->mark_saved();
    send(c, FavouriteChangedComposer{id, false});
    return true;
}

bool on_popular_tags(Hotel& h, Connection& c, Reader&) {
    // Arcturus's getTags: each active room's tags split on ';', so a room without any gives "".
    std::set<std::string> tags;
    for (const Room& r : h.rooms.all()) {
        if (!r.active) continue;
        if (r.tags.empty()) tags.insert("");
        for (const std::string& t : r.tags) tags.insert(t);
    }
    send(c, TagsComposer{tags});
    return true;
}

bool on_room_ad_rooms(Hotel& h, Connection& c, Reader&) {
    Rooms rooms = owned_by(h, c.user->id);
    for (const Room* r : with_rights(h, *c.user)) rooms.push_back(r);
    send(c, PromotableRoomsComposer{rooms});
    return true;
}

bool on_navigator_action(Hotel& h, Connection& c, Reader& r) {
    const std::string_view action = r.str();
    if (!r.ok()) return false;
    if (action == "random_friending_room") {
        std::vector<int32_t> ids;
        for (const Room& room : h.rooms.all())
            if (room.active) ids.push_back(room.id);
        if (ids.empty()) return true;
        uint32_t pick = 0;
        platform::random_bytes({reinterpret_cast<uint8_t*>(&pick), sizeof pick});
        send(c, RoomIdComposer{packets::out::ROOM_FORWARD, ids[pick % ids.size()]});
    } else if (text::iequals(action, "predefined_noob_lobby")) {
        send(c, RoomIdComposer{packets::out::ROOM_FORWARD, NOOB_LOBBY});
    } else {
        send(c, UserHomeRoomComposer{c.user->home_room(), c.user->home_room()});
    }
    return true;
}

bool on_navigator_settings(Hotel&, Connection& c, Reader&) {
    send(c, NewNavigatorSettingsComposer{navigator_of(*c.user).window});
    return true;
}

}  // namespace hotel
