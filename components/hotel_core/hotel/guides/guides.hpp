// The guide tool, as Arcturus's GuideManager does it as Nitro sees it: staff going on duty as guides (and guardians), someone asking
// for help and the first free guide who has not turned them down taking the request, the two chatting until either ends it, then
// the requester's feedback; reporting the other side to the moderators. Ambassadors alert someone in their room, and visit anyone.
//
// A tour stays after it ends until the requester gives feedback, or for five minutes (Arcturus's cleanup): until then, its requester
// cannot ask again, and the two can still talk through it, as Arcturus lets them.
//
// Not kept: the guardians' chat reviews. A bully report is taken only from someone muted (Arcturus's check is the wrong way round:
// anyone who may talk is told help requests are disabled), and goes to the moderators at once, as Arcturus's does when no guardian
// votes on it in time. Arcturus's 60-second search for another guide never runs (its condition cannot hold), so there is none here.
#pragma once

#include <cstdint>
#include <deque>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace hotel {

struct Hotel;
class Router;

struct GuideTour {
    int32_t requester_id = 0;
    std::string request;
    int32_t helper_id = 0;  // the guide it is with: attached, or helping once started; 0 while it has none
    std::vector<int32_t> declined;
    int64_t requested_s = 0;
    bool ended = false;
    int64_t ended_s = 0;
};

struct Guides {
    std::map<int32_t, bool> helpers;  // guides on duty: whether busy with a tour (by user id)
    std::set<int32_t> guardians;      // on duty for bully reports
    std::list<GuideTour> tours;
    std::deque<int64_t> waits;  // how long requests waited for a guide to take them, the latest last (for the average shown)
};

void listen_guides(Hotel& h);
void route_guides(Router& router);

}  // namespace hotel
