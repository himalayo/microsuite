#include "hotel/messenger/rooms.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hotel/common/random.hpp"
#include "hotel/hotel.hpp"
#include "hotel/messenger/composers.hpp"
#include "hotel/navigator/navigator.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"

namespace hotel {

namespace {

constexpr int32_t MAX_INVITED = 100;  // more than a friend list holds; a longer list is refused
constexpr int32_t BUBBLE_ALERT = 1;   // Arcturus's RoomChatMessageBubbles.ALERT

// Shuffles the list, as Java's Collections.shuffle.
template <typename T>
void shuffle(std::vector<T>& v) {
    for (size_t i = v.size(); i > 1; i--) std::swap(v[i - 1], v[size_t(random_below(int32_t(i)))]);
}

void forward_to_busy_room(Hotel& h, User& u, std::vector<RoomCategory> categories) {
    Connection* c = connection_of(u);
    if (!c) return;
    std::erase_if(categories, [&u](const RoomCategory& cat) { return cat.min_rank > u.rank().id; });
    shuffle(categories);
    for (const RoomCategory& cat : categories)
        for (const Room& room : h.rooms.all())
            if (room.active && room.category == cat.id) {
                if (room.user_count() > 0) return void(send(*c, RoomIdComposer{packets::out::ROOM_FORWARD, room.id}));
                break;  // Arcturus looks at the category's first active room only
            }
    send(*c, FindFriendsProcessResultComposer{false});
}

}  // namespace

bool on_send_room_invite(Hotel& h, Connection& c, Reader& r) {
    const int32_t count = r.i32();
    if (!r.ok() || count < 0 || count > MAX_INVITED) return false;
    std::vector<int32_t> ids(size_t(count), 0);
    for (int32_t& id : ids) id = r.i32();
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    User& me = *c.user;
    if (mute_left(me) > 0) return true;
    for (const int32_t id : ids) {
        User* to = id == 0 ? nullptr : h.users.find_by_id(id);
        if (to && to->online() && !to->settings.block_room_invites) send_to(*to, RoomInviteComposer{me.id, message});
    }
    return true;
}

bool on_follow_friend(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& me = *c.user;
    using Error = FollowFriendFailedComposer::Error;
    if (!h.friends.are_friends(me.id, id)) return send(c, FollowFriendFailedComposer{Error::NotInFriendList}), true;
    const User* to = h.users.find_by_id(id);
    if (!to || !to->online()) return send(c, FollowFriendFailedComposer{Error::FriendOffline}), true;
    if (!to->room) return send(c, FollowFriendFailedComposer{Error::FriendNotInRoom}), true;
    if (to->room != me.room) return send(c, RoomIdComposer{packets::out::ROOM_FORWARD, to->room->id}), true;
    if (const RoomUnit* unit = me.room->unit_of(me)) {
        const std::string text = to->username() + " is in this room too!";  // the base data's stalk.failed.same.room
        send(c, RoomChatComposer{packets::out::ROOM_USER_WHISPER, unit->id, text, 0, BUBBLE_ALERT});
    }
    return true;
}

bool on_find_new_friends(Hotel& h, Connection& c, Reader&) {
    const bool queued = query_for(h, *c.user, {{"HGETALL", "navigator:flatcats"}}, [](Hotel& h, User& u, core::redis::Result& res) {
        std::vector<RoomCategory> categories;
        if (res.ok) read_room_categories(res.replies[0], categories);
        forward_to_busy_room(h, u, std::move(categories));
    });
    if (!queued) forward_to_busy_room(h, *c.user, {});
    return true;
}

}  // namespace hotel
