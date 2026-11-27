#include "hotel/users/activity.hpp"

#include <string_view>

#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/users/achievements.hpp"

namespace hotel {

namespace {

struct Seen {
    std::string_view action, achievement;
};

constexpr Seen SEEN[] = {
    {"forum.can.read.seen", "SelfModForumCanReadSeen"},
    {"forum.can.post.seen", "SelfModForumCanPostSeen"},
    {"forum.can.start.thread.seen", "SelfModForumCanPostThrdSeen"},
    {"forum.can.moderate.seen", "SelfModForumCanModerateSeen"},
    {"room.settings.doormode.seen", "SelfModDoorModeSeen"},
    {"room.settings.walkthrough.seen", "SelfModWalkthroughSeen"},
    {"room.settings.chat.scrollspeed.seen", "SelfModChatScrollSpeedSeen"},
    {"room.settings.chat.hearrange.seen", "SelfModChatHearRangeSeen"},
    {"room.settings.chat.floodfilter.seen", "SelfModChatFloodFilterSeen"},
};

}  // namespace

bool on_user_activity(Hotel& h, Connection& c, Reader& r) {
    const std::string_view type = r.str(), value = r.str(), action = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (type == "Quiz" && text::iequals(value, "7")) progress_achievement_named(h, u, "SafetyQuizGraduate", 1);
    for (const Seen& s : SEEN)
        if (action == s.action) progress_achievement_named(h, u, s.achievement, 1);
    return true;
}

}  // namespace hotel
