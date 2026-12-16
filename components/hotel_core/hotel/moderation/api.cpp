// The moderation module's part of the hotel's API (moderation.proto): muting and unmuting, as Arcturus's :mute and :unmute do.
//
// Arcturus also tells the room of a mute and an unmute (IgnoreResult 2 and 3, its RoomUserIgnoredComposer MUTED and UNIGNORED),
// which Nitro reads as the result of the listener's own ignoring: 2 puts the user on everyone's ignore list and drops the oldest
// one there, 3 takes them off it, even for those who had ignored them. Neither is sent here.
#include <algorithm>

#include "core/clock.hpp"
#include "hotel/moderation/moderation.api.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel::moderation_api {

namespace msg = api::moderation;

namespace {
constexpr int32_t TALK_AGAIN = 3;  // Arcturus's unMute: FloodCounterComposer(3)
}  // namespace

void mute(Hotel& h, const msg::Mute& r, api::Answer<msg::Done> answer) {
    User* u = h.users.find_by_id(r.user_id);
    if (!u || !u->online()) return answer.status(api::Status::NOT_FOUND);
    if (r.seconds <= 0) return answer.status(api::Status::BAD_REQUEST);
    if (u->rank().no_mute == Access::Yes) return answer.status(api::Status::REFUSED);
    mute_user(*u, r.seconds);
    answer({});
}

// Muted hotel-wide, or in the room they are in (Arcturus's Room.isMuted: its list of muted users; not the whole room muted), and no
// longer. Arcturus's :unmute mutes them in the room for a minute instead (muteHabbo(habbo, 1)): here they are let talk.
void unmute(Hotel& h, const msg::Unmute& r, api::Answer<msg::Unmuted> answer) {
    User* u = h.users.find_by_id(r.user_id);
    if (!u || !u->online()) return answer.status(api::Status::NOT_FOUND);
    const int64_t now_s = core::now_us() / core::US_PER_S;
    const bool hotel_wide = mute_left(*u) > 0;
    bool in_room = false;
    if (u->room) {
        std::vector<Room::Mute>& mutes = u->room->mutes;
        const auto it = std::ranges::find(mutes, u->id, &Room::Mute::user_id);
        in_room = it != mutes.end() && it->end_s > now_s;
        if (it != mutes.end()) mutes.erase(it);
    }
    if (hotel_wide) {
        u->room_state.mute_end_s = 0;
        send_to(*u, SecondsComposer{packets::out::FLOOD_COUNTER, TALK_AGAIN});
    }
    answer({.was_muted = hotel_wide || in_room});
}

}  // namespace hotel::moderation_api
