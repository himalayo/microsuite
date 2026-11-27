#include "hotel/navigator/navigator.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "core/clock.hpp"
#include "core/redis.hpp"
#include "hotel/common/text.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/navigator/composers.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {
const char* TAG = "navigation";

// The part of s before sep, taken off s; the whole of s when there is no sep.
std::string_view take(std::string_view& s, char sep) {
    const size_t end = s.find(sep);
    const std::string_view part = s.substr(0, end);
    s = end == std::string_view::npos ? std::string_view{} : s.substr(end + 1);
    return part;
}

bool to_int(std::string_view s, int32_t& out) {
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size();
}

bool to_flag(std::string_view s, bool& out) {
    if (s != "0" && s != "1") return false;
    out = s == "1";
    return true;
}

// The user's display of the result list with this code, added when there is none yet; nullptr when the user already has
// MAX_LIST_DISPLAYS of them.
NavigatorListDisplay* list_display(User& user, std::string_view code) {
    code = text::cut_chars(code, LIST_CODE_MAX_CHARS);
    for (NavigatorListDisplay& d : user.navigator.lists)
        if (d.code == code) return &d;
    if (user.navigator.lists.size() >= MAX_LIST_DISPLAYS) return nullptr;
    return &user.navigator.lists.emplace_back(NavigatorListDisplay{.code = std::string(code)});
}
}  // namespace

bool add_saved_search(Hotel& h, User& user, std::string_view code, std::string_view filter) {
    if (user.navigator.saved_searches.size() >= MAX_SAVED_SEARCHES) {
        LOGW(TAG, "user %ld has %zu saved searches: no more", long(user.id), user.navigator.saved_searches.size());
        return false;
    }
    if (h.next_saved_search_id == INT32_MAX) {
        LOGW(TAG, "no saved search ids left");
        return false;
    }
    user.navigator.saved_searches.push_back({h.next_saved_search_id++, std::string(text::cut_chars(code, SAVED_SEARCH_MAX_CHARS)),
                                   std::string(text::cut_chars(filter, SAVED_SEARCH_MAX_CHARS))});
    user.mark_saved();
    return true;
}

bool parse_room_category(std::string_view id, std::string_view value, RoomCategory& out) {
    RoomCategory c;
    if (!to_int(id, c.id) || !to_int(take(value, '|'), c.min_rank) || !to_int(take(value, '|'), c.max_user_count) ||
        !to_flag(take(value, '|'), c.can_trade) || !to_flag(take(value, '|'), c.official) || !to_int(take(value, '|'), c.list_type) ||
        !to_int(take(value, '|'), c.order))
        return false;
    const size_t bar = value.find('|');
    if (bar == std::string_view::npos) return false;
    c.caption_save = value.substr(0, bar);
    c.caption = value.substr(bar + 1);  // last, so it may hold a '|'
    out = c;
    return true;
}

bool read_room_categories(const core::resp::Reply& reply, std::vector<RoomCategory>& out) {
    if (reply.type != core::resp::Reply::Type::Array || reply.items.size() % 2 != 0) return false;
    for (size_t i = 0; i < reply.items.size(); i += 2) {
        RoomCategory c;
        if (reply.items[i].is_bulk() && reply.items[i + 1].is_bulk() && parse_room_category(reply.items[i].str, reply.items[i + 1].str, c))
            out.push_back(c);
    }
    std::ranges::sort(out, [](const RoomCategory& a, const RoomCategory& b) { return a.id > b.id; });  // Arcturus's compareTo
    return true;
}

bool on_navigator_init(Hotel&, Connection& c, Reader&) {
    const User& u = *c.user;
    return send(c, NewNavigatorSettingsComposer{u.navigator.window}) && send(c, NewNavigatorMetaDataComposer{}) &&
           send(c, NewNavigatorLiftedRoomsComposer{}) && send(c, NewNavigatorCollapsedCategoriesComposer{}) &&
           send(c, NavigatorSavedSearchesComposer{u.navigator.saved_searches}) && send(c, NewNavigatorEventCategoriesComposer{});
}

bool on_navigator_settings_save(Hotel&, Connection& c, Reader& r) {
    NavigatorWindow w;
    w.x = r.i32();
    w.y = r.i32();
    w.width = r.i32();
    w.height = r.i32();
    w.open_searches = r.boolean();
    r.i32();  // unused, as in Arcturus
    if (!r.ok()) return false;
    c.user->navigator.window = w;
    return true;
}

namespace {
bool set_list_collapsed(Connection& c, Reader& r, bool collapsed) {
    const std::string_view code = r.str();
    if (!r.ok()) return false;
    if (NavigatorListDisplay* d = list_display(*c.user, code)) d->collapsed = collapsed;
    return true;
}
}  // namespace

bool on_navigator_list_collapse(Hotel&, Connection& c, Reader& r) { return set_list_collapsed(c, r, true); }
bool on_navigator_list_open(Hotel&, Connection& c, Reader& r) { return set_list_collapsed(c, r, false); }

// Arcturus keys the mode by the category's caption_save when code is a room category's caption. Room categories are in Redis, so
// that waits for the room lists, which are what read these modes; until then the code is kept as sent.
bool on_navigator_list_mode(Hotel&, Connection& c, Reader& r) {
    const std::string_view code = r.str();
    const int32_t mode = r.i32();
    if (!r.ok()) return false;
    if (NavigatorListDisplay* d = list_display(*c.user, code)) d->thumbnails = mode == 1;
    return true;
}

bool on_saved_search_add(Hotel& h, Connection& c, Reader& r) {
    const std::string_view code = r.str();
    const std::string_view filter = r.str();
    if (!r.ok()) return false;
    add_saved_search(h, *c.user, code, filter);
    return send(c, NavigatorSavedSearchesComposer{c.user->navigator.saved_searches});
}

bool on_saved_search_delete(Hotel&, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (std::erase_if(u.navigator.saved_searches, [id](const SavedSearch& s) { return s.id == id; }) == 0) return true;
    u.mark_saved();
    return send(c, NavigatorSavedSearchesComposer{u.navigator.saved_searches});
}

bool on_room_categories(Hotel& h, Connection& c, Reader&) {
    auto deliver = [](User& user, std::span<const RoomCategory> all) {
        Connection* conn = connection_of(user);
        if (!conn) return;
        std::vector<RoomCategory> mine;  // the ones the user's rank may see, as Arcturus's roomCategoriesForHabbo
        for (const RoomCategory& cat : all)
            if (cat.min_rank <= user.rank().id) mine.push_back(cat);
        if (!send(*conn, RoomCategoriesComposer{mine})) LOGW(TAG, "RoomCategories for user %ld does not fit", long(user.id));
    };
    const bool queued = query_for(h, *c.user, {{"HGETALL", "navigator:flatcats"}}, [deliver](Hotel&, User& user, core::redis::Result& res) {
        if (!res.ok) {
            LOGW(TAG, "Redis unavailable: empty RoomCategories for user %ld", long(user.id));
            return deliver(user, {});
        }
        std::vector<RoomCategory> all;
        if (!read_room_categories(res.replies[0], all)) LOGW(TAG, "navigator:flatcats is not a hash");
        deliver(user, all);
    });
    if (!queued) {
        LOGW(TAG, "Redis queue full: empty RoomCategories for user %ld", long(c.user->id));
        deliver(*c.user, {});
    }
    return true;
}

namespace {
using Action = NavigatorResultList::Action;

const NavigatorListDisplay* find_display(const User& u, std::string_view code) {
    for (const NavigatorListDisplay& d : u.navigator.lists)
        if (d.code == code) return &d;
    return nullptr;
}

// A list with the user's display for it: list mode by mode_key (default_thumbnails when they have not picked one), collapsed by
// display_key, as Arcturus's getListModeForCategory and getDisplayModeForCategory, which a few lists call with different keys.
NavigatorResultList make_list(const User& u, std::string_view code, std::string_view query, Action action, std::string_view mode_key,
                              bool default_thumbnails, std::string_view display_key) {
    NavigatorResultList l{.code = code, .query = query, .action = action, .rooms = {}};
    const NavigatorListDisplay* mode = find_display(u, mode_key);
    l.thumbnails = mode ? mode->thumbnails : default_thumbnails;
    const NavigatorListDisplay* display = find_display(u, display_key);
    l.collapsed = display && display->collapsed;
    return l;
}
NavigatorResultList make_list(const User& u, std::string_view code, bool default_thumbnails = false) {
    return make_list(u, code, "", Action::None, code, default_thumbnails, code);
}

// Whether the user sees a room in lists that hide invisible ones: Arcturus shows them only to acc_enteranyroom and
// acc_anyroomowner, which no rank here has.
bool listed(const Room& r) { return r.state != RoomState::Invisible; }

constexpr std::string_view STAFF_PICKS = "Staff Picks";  // navigator_publiccats 1, hotel.navigator.staffpicks.categoryid

void sort_rooms(std::vector<const Room*>& rooms, size_t max = SIZE_MAX) {
    std::ranges::sort(rooms, navigator_order);
    if (rooms.size() > max) rooms.resize(max);
}

std::vector<const Room*> rooms_owned(const RoomStore& rooms, const User& u) {
    std::vector<const Room*> out;
    for (const Room& r : rooms.all())
        if (r.owner_id == u.id) out.push_back(&r);
    sort_rooms(out);
    return out;
}

// The user's favourites that still exist; an invisible one only for its owner (Arcturus: for anyone with rights).
std::vector<const Room*> rooms_favorite(const RoomStore& rooms, const User& u) {
    std::vector<const Room*> out;
    for (const int32_t id : u.navigator.favorite_rooms)
        if (const Room* r = rooms.find(id); r && (listed(*r) || r->owner_id == u.id)) out.push_back(r);
    sort_rooms(out);
    return out;
}

// Rooms with someone in them, at most NAVIGATOR_POPULAR_MAX: none until rooms can be entered.
std::vector<const Room*> rooms_popular(const RoomStore& rooms) {
    std::vector<const Room*> out;
    for (const Room& r : rooms.all())
        if (r.user_count() > 0) out.push_back(&r);
    sort_rooms(out, NAVIGATOR_POPULAR_MAX);
    return out;
}

// The best-scored rooms, at most 25 (Arcturus's getTopRatedRooms), in navigator order.
std::vector<const Room*> rooms_top_rated(const RoomStore& rooms) {
    std::vector<const Room*> out;
    for (const Room& r : rooms.all()) out.push_back(&r);
    std::ranges::stable_sort(out, [](const Room* a, const Room* b) { return a->score > b->score; });
    if (out.size() > 25) out.resize(25);
    sort_rooms(out);
    return out;
}

// Arcturus's NavigatorManager.getRoomsForCategory: the rooms of a list by its code, false for a code that is not one. Lists of
// things that do not exist here (public rooms, promotions, visits, groups, rights, friends in rooms) are empty.
bool rooms_for_code(const RoomStore& rooms, std::string_view code, const User& u, std::vector<const Room*>& out) {
    if (code == "my") out = rooms_owned(rooms, u);
    else if (code == "favorites") out = rooms_favorite(rooms, u);
    else if (code == "popular") out = rooms_popular(rooms);
    else if (code == "highest_score") out = rooms_top_rated(rooms);
    else if (code == "history_freq" || code == "my_groups" || code == "with_rights" || code == "official-root" ||
             code == "categories" || code == "with_friends") out.clear();
    else return false;
    return true;
}

bool is_view(std::string_view v) {
    return v == "hotel_view" || v == "myworld_view" || v == "official_view" || v == "roomads_view" || v == "favorites";
}

// A query's filter field and value: "owner:bob" is owner, bob; an unknown field searches anything for the value; no ':' searches
// anything for the whole query, as does a field with nothing after it (Arcturus then looks for the whole "owner:" text).
void parse_query(std::string_view query, std::string_view& field, std::string_view& value) {
    field = "anything";
    value = query;
    const size_t colon = query.find(':');
    if (colon == std::string_view::npos) return;
    const std::string_view f = query.substr(0, colon);
    std::string_view rest = query.substr(colon + 1);
    rest = rest.substr(0, rest.find(':'));  // Arcturus's split(":") takes parts[1] only
    const bool known = f == "anything" || f == "owner" || f == "roomname" || f == "tag" || f == "desc";
    if (!rest.empty()) {
        value = rest;
        if (known) field = f;
    } else if (known) {
        field = f;
    }
}

// navigator_filter's comparisons: owner and tag equal (any case), the others contain the value (any case).
bool matches(const Room& r, std::string_view field, std::string_view value) {
    const auto any_tag = [&](auto&& pred) { return std::ranges::any_of(r.tags, [&](const std::string& t) { return pred(t); }); };
    if (field == "owner") return text::iequals(r.owner_name, value);
    if (field == "roomname") return text::icontains(r.name, value);
    if (field == "tag") return any_tag([&](std::string_view t) { return text::iequals(t, value); });
    if (field == "desc") return text::icontains(r.description, value);
    return text::icontains(r.owner_name, value) || text::icontains(r.name, value) || text::icontains(r.description, value) ||
           any_tag([&](std::string_view t) { return text::icontains(t, value); });
}

// Every listed room matching the query, as Arcturus's findRooms (fewest users, then newest, first; at most
// NAVIGATOR_SEARCH_MAX) and toQueryResults (one "query" list, shown as a list).
NavigatorResultList search_rooms(const RoomStore& rooms, std::string_view field, std::string_view value) {
    NavigatorResultList l{.code = "query", .query = "", .rooms = {}};
    for (const Room& r : rooms.all())
        if (listed(r) && matches(r, field, value)) l.rooms.push_back(&r);
    std::ranges::sort(l.rooms, [](const Room* a, const Room* b) {
        if (a->user_count() != b->user_count()) return a->user_count() < b->user_count();
        return a->id > b->id;
    });
    if (l.rooms.size() > NAVIGATOR_SEARCH_MAX) l.rooms.resize(NAVIGATOR_SEARCH_MAX);
    sort_rooms(l.rooms);
    return l;
}

// myworld_view: my rooms, always; then favourites, frequently visited, groups, friends' rooms and rights, each only when not empty.
std::vector<NavigatorResultList> myworld_lists(const RoomStore& all, const User& u) {
    std::vector<NavigatorResultList> lists;
    lists.push_back(make_list(u, "my"));
    lists.back().rooms = rooms_owned(all, u);
    for (const std::string_view code : {"favorites", "history_freq", "my_groups", "with_friends", "with_rights"}) {
        std::vector<const Room*> rooms;
        rooms_for_code(all, code, u, rooms);
        if (rooms.empty()) continue;
        lists.push_back(make_list(u, code));
        lists.back().rooms = std::move(rooms);
    }
    return lists;
}

// hotel_view: popular (thumbnails, as hotel.navigator.popular.listtype), then for each category with rooms its at most
// NAVIGATOR_CATEGORY_MAX rooms, captioned and with "more", ordered by the category's order_num, then id. Sent once Redis has
// answered with the categories; with popular alone when it cannot be reached.
void send_hotel_view(Hotel& h, User& user, std::string view, std::string query) {
    auto deliver = [view = std::move(view), query = std::move(query)](const RoomStore& all, User& user,
                                                                     std::span<const RoomCategory> categories) {
        Connection* c = connection_of(user);
        if (!c) return;
        std::vector<NavigatorResultList> lists;
        lists.push_back(make_list(user, "popular", true));
        lists.back().rooms = rooms_popular(all);
        std::vector<const RoomCategory*> by_order;
        for (const RoomCategory& cat : categories) by_order.push_back(&cat);
        std::ranges::sort(by_order, [](const RoomCategory* a, const RoomCategory* b) { return a->id < b->id; });
        std::ranges::stable_sort(by_order, [](const RoomCategory* a, const RoomCategory* b) { return a->order < b->order; });
        for (const RoomCategory* cat : by_order) {
            std::vector<const Room*> rooms;
            for (const Room& r : all.all())
                if (r.category == cat->id) rooms.push_back(&r);
            if (rooms.empty()) continue;
            sort_rooms(rooms, NAVIGATOR_CATEGORY_MAX);
            lists.push_back(make_list(user, cat->caption, cat->caption, Action::More, cat->caption_save, false, cat->caption_save));
            lists.back().rooms = std::move(rooms);
        }
        if (!send(*c, NewNavigatorSearchResultsComposer{view, query, lists}))
            LOGW(TAG, "NewNavigatorSearchResults for user %ld does not fit", long(user.id));
    };
    const bool queued = query_for(h, user, {{"HGETALL", "navigator:flatcats"}}, [deliver](Hotel& h, User& user, core::redis::Result& res) {
        if (!res.ok) {
            LOGW(TAG, "Redis unavailable: hotel view for user %ld without its categories", long(user.id));
            return deliver(h.rooms, user, {});
        }
        std::vector<RoomCategory> categories;
        read_room_categories(res.replies[0], categories);
        deliver(h.rooms, user, categories);
    });
    if (!queued) {
        LOGW(TAG, "Redis queue full: hotel view for user %ld without its categories", long(user.id));
        deliver(h.rooms, user, {});
    }
}
}  // namespace

bool on_navigator_search(Hotel& h, Connection& c, Reader& r) {
    std::string_view view = r.str();
    const std::string_view query = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (view == "query" || view == "groups") view = "hotel_view";

    if (!is_view(view)) {
        NavigatorResultList list = make_list(u, view, query, Action::None, view, false, view);
        if (rooms_for_code(h.rooms, view, u, list.rooms)) return send(c, NewNavigatorSearchResultsComposer{view, query, std::span{&list, 1}});
        // Arcturus searches the hotel view's rooms of the category with this caption here; only with a query, and none of its lists
        // here offers one. Left out until rooms can be entered and the category lists can fill up.
        return true;
    }
    if (query.empty()) {
        std::vector<NavigatorResultList> lists;
        if (view == "hotel_view") {
            send_hotel_view(h, u, std::string(view), std::string(query));
            return true;
        }
        if (view == "myworld_view") {
            lists = myworld_lists(h.rooms, u);
        } else if (view == "official_view") {
            lists.push_back(make_list(u, "official-root", true));  // public rooms: none
            // The public categories with rooms: only the Staff Picks have any (navigator_publiccats' 1, a list).
            NavigatorResultList picks = make_list(u, "", STAFF_PICKS, Action::None, STAFF_PICKS, false, STAFF_PICKS);
            const bool all = u.rank().enter_any_room == Access::Yes || u.rank().any_room_owner == Access::Yes;
            for (const Room& room : h.rooms.all())
                if (room.staff_pick && (all || listed(room))) picks.rooms.push_back(&room);
            sort_rooms(picks.rooms);
            if (!picks.rooms.empty()) lists.push_back(std::move(picks));
        } else if (view == "roomads_view") {
            lists.push_back(make_list(u, "categories", "", Action::None, "categories", false, "official-root"));  // events: none
        } else {  // favorites
            lists.push_back(make_list(u, "favorites", "", Action::None, "favorites", false, "popular"));
            lists.back().rooms = rooms_favorite(h.rooms, u);
        }
        return send(c, NewNavigatorSearchResultsComposer{view, query, lists});
    }
    std::string_view field, value;
    parse_query(query, field, value);
    const NavigatorResultList list = search_rooms(h.rooms, field, value);
    return send(c, NewNavigatorSearchResultsComposer{view, query, std::span{&list, 1}});
}

bool on_can_create_room(Hotel& h, Connection& c, Reader&) {
    const int64_t now_s = core::now_us() / core::US_PER_S;
    return send(c, CanCreateRoomComposer{int32_t(h.rooms.owned_by(c.user->id)), max_rooms(*c.user, now_s)});
}

bool on_create_room(Hotel& h, Connection& c, Reader& r) {
    std::string name{r.str()};
    std::string description{r.str()};
    std::string model{r.str()};
    const int32_t category_id = r.i32();
    const int32_t users_max = r.i32();
    const int32_t trade_mode = r.i32();
    if (!r.ok()) return false;
    const User& me = *c.user;
    std::vector<core::redis::Command> commands{{"HEXISTS", "room_models", model},
                                               {"HGET", "navigator:flatcats", std::to_string(category_id)}};
    auto create = [name = std::move(name), description = std::move(description), model = std::move(model), category_id,
                   users_max, trade_mode](Hotel& h, User& user, core::redis::Result& res) {
        Connection* conn = connection_of(user);
        if (!conn) return;
        if (!res.ok) return LOGW(TAG, "Redis unavailable: room for user %ld not created", long(user.id));
        // In Arcturus's order; each failure but the room limit is a client sending what Nitro would not, so it is only logged.
        if (res.replies[0].type != core::resp::Reply::Type::Integer || res.replies[0].integer != 1)
            return LOGW(TAG, "user %ld: no room model \"%s\"", long(user.id), model.c_str());
        RoomCategory category;
        if (!res.replies[1].is_bulk() || !parse_room_category(std::to_string(category_id), res.replies[1].str, category) ||
            category.min_rank > user.rank().id)
            return LOGW(TAG, "user %ld: category %ld does not exist or is above their rank", long(user.id), long(category_id));
        if (users_max > ROOM_MAX_USERS || trade_mode > 2) return LOGW(TAG, "user %ld: bad max users or trade mode", long(user.id));
        if (text::chars(text::trim(name)) < ROOM_NAME_MIN_CHARS || text::chars(name) > ROOM_NAME_MAX_CHARS ||
            text::chars(description) > ROOM_DESCRIPTION_MAX_CHARS)
            return LOGW(TAG, "user %ld: room name or description of the wrong length", long(user.id));
        const int32_t count = int32_t(h.rooms.owned_by(user.id));
        const int32_t max = max_rooms(user, core::now_us() / core::US_PER_S);
        if (count >= max) return void(send(*conn, CanCreateRoomComposer{count, max}));
        const Room* room = h.rooms.create(user.id, user.username(), name, description, model, category_id, users_max, trade_mode);
        if (!room) return LOGW(TAG, "the hotel has %zu rooms, its most: room for user %ld not created", core::MAX_ROOMS, long(user.id));
        send(*conn, RoomCreatedComposer{*room});
    };
    if (!query_for(h, me, std::move(commands), std::move(create)))
        LOGW(TAG, "Redis queue full: room for user %ld not created", long(me.id));
    return true;
}

bool on_delete_room(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const User& u = *c.user;
    Room* room = h.rooms.find(id);
    if (!room) return true;
    if (room->owner_id != u.id) {
        LOGW(TAG, "user %ld tried to delete room %ld of user %ld", long(u.id), long(id), long(room->owner_id));
        return true;
    }
    if (u.home_room() == id) return true;  // as Arcturus: a home room stays
    eject_all(h, *room);
    // Arcturus's ejectUserFurni: the owner's furniture back to them, all told new at once (even none), then each picked up.
    // Others' furniture goes with the room.
    std::vector<int32_t> owned;
    for (const RoomItem& item : room->items)
        if (item.owner_id == room->owner_id) owned.push_back(item.id);
    if (User* owner = h.users.find_by_id(room->owner_id); owner && owner->online())
        send_to(*owner, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, owned});
    for (const int32_t item_id : owned) pick_up(h, *room, item_id);
    h.rooms.remove(id);
    return true;
}

bool on_toggle_staff_pick(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const User& u = *c.user;
    Room* room = u.rank().staff_pick == Access::Yes ? h.rooms.find_active(id) : nullptr;
    if (!room) return true;
    room->staff_pick = !room->staff_pick;
    h.rooms.changed(*room);
    if (User* owner = h.users.find_by_id(room->owner_id); room->staff_pick && owner && owner->online())
        progress_achievement_named(h, *owner, "Spr", 1);
    return send(c, RoomDataComposer{*room, u, true, false}), true;
}

void listen_navigator(Events& events) {
    // Arcturus adds the navigator's default searches to a user once and sends them then; later logins get them when the navigator
    // asks. Last of the login's packets.
    events.listen<UserLoggedIn>([](Hotel& h, const UserLoggedIn& e) {
        User& u = e.user;
        if (u.navigator.got_default_saved_searches) return;
        u.navigator.got_default_saved_searches = true;
        u.mark_saved();
        for (const char* code : DEFAULT_SAVED_SEARCHES) add_saved_search(h, u, code, "");
        send_to(u, NavigatorSavedSearchesComposer{u.navigator.saved_searches});
    });
}

}  // namespace hotel
