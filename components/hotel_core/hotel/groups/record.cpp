#include "hotel/groups/record.hpp"

#include <cstdint>

#include "hotel/groups/membership.hpp"
#include "hotel/hotel.hpp"
#include "hotel/persist/record.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using namespace record;

constexpr int32_t MAX_FORUM_ACCESS = int32_t(ForumAccess::Owner);
constexpr int32_t MAX_STATE = int32_t(GroupState::LargeClosed);

ForumAccess access(const cJSON* o, const char* name, ForumAccess fallback) {
    const int32_t v = int32(o, name, int32_t(fallback));
    return v >= 0 && v <= MAX_FORUM_ACCESS ? ForumAccess(v) : fallback;
}

}  // namespace

void group_to_record(const Hotel& h, const Group& g, cJSON* o) {
    add(o, "owner", g.owner_id);
    add(o, "room", g.room_id);
    add(o, "name", g.name);
    add(o, "description", g.description);
    add(o, "badge", g.badge);
    add(o, "state", int32_t(g.state));
    add_bool(o, "rights", g.rights);
    add(o, "colour_one", g.colour_one);
    add(o, "colour_two", g.colour_two);
    add_time(o, "created", g.created_s);
    add_bool(o, "forum", g.forum);
    add(o, "read_forum", int32_t(g.read_forum));
    add(o, "post_messages", int32_t(g.post_messages));
    add(o, "post_threads", int32_t(g.post_threads));
    add(o, "mod_forum", int32_t(g.mod_forum));
    add_objects(o, "members", g.members, [](cJSON* e, const GroupMember& m) {
        add(e, "user", m.user_id);
        add(e, "rank", int32_t(m.rank));
        add_time(e, "since", m.since_s);
    });
    cJSON* favourites = cJSON_CreateArray();
    for (const GroupMember& m : g.members)
        if (const User* u = h.users.find_by_id(m.user_id); u && u->groups.favourite == &g)
            cJSON_AddItemToArray(favourites, cJSON_CreateNumber(m.user_id));
    cJSON_AddItemToObject(o, "favourites", favourites);
}

void group_from_record(Hotel& h, const cJSON* o, Group& g) {
    g.owner_id = int32(o, "owner", g.owner_id);
    g.room_id = int32(o, "room", g.room_id);
    g.name = string(o, "name", g.name);
    g.description = string(o, "description", g.description);
    g.badge = string(o, "badge", g.badge);
    if (const int32_t state = int32(o, "state", 0); state >= 0 && state <= MAX_STATE) g.state = GroupState(state);
    g.rights = boolean(o, "rights", g.rights);
    g.colour_one = int32(o, "colour_one", g.colour_one);
    g.colour_two = int32(o, "colour_two", g.colour_two);
    g.created_s = time_s(o, "created", g.created_s);
    g.forum = boolean(o, "forum", g.forum);
    g.read_forum = access(o, "read_forum", g.read_forum);
    g.post_messages = access(o, "post_messages", g.post_messages);
    g.post_threads = access(o, "post_threads", g.post_threads);
    g.mod_forum = access(o, "mod_forum", g.mod_forum);
    g.members.clear();
    each_object(o, "members", [&](const cJSON* e) {
        const int32_t user = int32(e, "user", 0);
        const int32_t rank = int32(e, "rank", -1);
        // Each user once, and only users still there: one removed while the group was not saved is left out.
        if (user <= 0 || rank < 0 || rank > int32_t(GroupRank::Requested) || g.member(user) || !h.users.find_by_id(user)) return;
        g.members.push_back({user, GroupRank(rank), time_s(e, "since", 0)});
    });
    link_group(h, g);
    each_id(o, "favourites", [&](int32_t user) {
        if (User* u = h.users.find_by_id(user); u && g.has_member(user)) u->groups.favourite = &g;
    });
}

}  // namespace hotel
