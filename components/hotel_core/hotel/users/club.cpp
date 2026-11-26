#include "hotel/users/club.hpp"

#include "hotel/hotel.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

bool send_user_club(Connection& c, User& user, int32_t response_type, int64_t now_s) {
    const bool sent = send(c, UserClubComposer{user, response_type, now_s});
    user.club_message_last_modified_s = now_s;
    return sent;
}

void club_changed(User& user, int64_t now_s) {
    Connection* c = connection_of(user);
    if (!c) return;
    send_user_club(*c, user, UserClubComposer::RESPONSE_NORMAL, now_s);
    send(*c, UserPermissionsComposer{user, now_s});
}

void add_club(Hotel& h, User& user, int64_t seconds, int64_t now_s) {
    const bool joined = !user.inventory.club.active(now_s);
    user.inventory.club.add(seconds, now_s);
    if (joined) h.events.publish(h, ClubJoined{user});
    club_changed(user, now_s);
}

void expire_club(UserStore& users, int64_t now_s) {
    for (User& u : users)
        if (u.inventory.club.expire(now_s)) club_changed(u, now_s);
}

}  // namespace hotel
