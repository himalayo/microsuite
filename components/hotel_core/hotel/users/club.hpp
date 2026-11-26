// Sending a user's Habbo Club status, and ending club periods that have run out. The history itself is in
// inventory::ClubComponent.
#pragma once

#include <cstdint>

namespace hotel {

struct Connection;
struct Hotel;
struct User;
class UserStore;

// UserClub, then records when it was sent: its next "minutes since last modified" counts from now, as Arcturus does.
bool send_user_club(Connection& c, User& user, int32_t response_type, int64_t now_s);

// The club status changed (given, taken away or run out): an online user's client gets UserClub and UserPermissions, whose club level
// follows it.
void club_changed(User& user, int64_t now_s);

// Gives the user seconds of Habbo Club (on to the current period, or a new one: ClubJoined), then club_changed.
void add_club(Hotel& h, User& user, int64_t seconds, int64_t now_s);

// Once a second, from housekeeping: ends the periods that have run out, like Arcturus's SubscriptionScheduler.
void expire_club(UserStore& users, int64_t now_s);

}  // namespace hotel
