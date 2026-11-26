#include "hotel/navigator/record.hpp"

#include <algorithm>

#include "core/config.hpp"
#include "hotel/hotel.hpp"
#include "hotel/navigator/navigator.hpp"
#include "hotel/persist/record.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using namespace record;

void save(Hotel&, const UserSaving& e) {
    const User& u = e.user;
    cJSON* o = e.record;
    add_bool(o, "got_default_saved_searches", u.navigator.got_default_saved_searches);
    add_ids(o, "favorite_rooms", u.navigator.favorite_rooms);
    add_objects(o, "saved_searches", u.navigator.saved_searches, [](cJSON* x, const SavedSearch& s) {
        add(x, "id", s.id);
        add(x, "code", s.code);
        add(x, "filter", s.filter);
    });
}

void load(Hotel& h, const UserLoading& e) {
    User& u = e.user;
    const cJSON* o = e.record;
    u.navigator.got_default_saved_searches = boolean(o, "got_default_saved_searches", u.navigator.got_default_saved_searches);
    u.navigator.favorite_rooms.clear();
    each_id(o, "favorite_rooms", [&u](int32_t id) {
        if (u.navigator.favorite_rooms.size() < size_t(core::MAX_FAVORITE_ROOMS) && std::ranges::find(u.navigator.favorite_rooms, id) == u.navigator.favorite_rooms.end())
            u.navigator.favorite_rooms.push_back(id);
    });
    if (cJSON_IsArray(item(o, "saved_searches"))) {
        u.navigator.saved_searches.clear();
        each_object(o, "saved_searches", [&u](const cJSON* s) {
            const int32_t id = int32(s, "id", 0);
            // Not the last id there is. Past the limit, the rest are dropped.
            if (id > 0 && id < INT32_MAX && u.navigator.saved_searches.size() < MAX_SAVED_SEARCHES)
                u.navigator.saved_searches.push_back({id, string(s, "code"), string(s, "filter")});
        });
    }
    for (const SavedSearch& s : u.navigator.saved_searches)  // a counter behind its ids would hand them out again
        h.next_saved_search_id = std::max(h.next_saved_search_id, s.id + 1);
}

}  // namespace

void listen_navigator_record(Events& events) {
    events.listen<UserSaving>(save);
    events.listen<UserLoading>(load);
}

}  // namespace hotel
