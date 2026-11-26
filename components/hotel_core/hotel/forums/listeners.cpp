#include "hotel/events.hpp"
#include "hotel/forums/forums.hpp"
#include "hotel/hotel.hpp"

namespace hotel {

void listen_forums(Hotel& h) {
    // A group gone takes its forum: its threads, their posts, its views.
    h.events.listen<GroupChanged>([](Hotel& h, const GroupChanged& e) {
        if (!h.groups.find(e.group_id)) h.forums.remove_group(e.group_id);
    });
}

}  // namespace hotel
