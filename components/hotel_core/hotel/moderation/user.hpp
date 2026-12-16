// What moderation keeps of each user (moderation_of(user)), as data: their sanctions, a ban, and how many calls for help they made.
// Saved with the user (hotel/moderation/record.cpp). Times are on core::now_us()'s clock, in seconds.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "hotel/users/users.hpp"

namespace hotel {

// One sanction given (Arcturus's sanctions row): its level on the ladder (hotel/moderation/support.hpp), until when the user is on
// probation for it (0 when that is over and seen), why, and what it locked.
struct Sanction {
    int32_t level = 1;
    int64_t probation_until_s = 0;
    std::string reason;
    int64_t trade_locked_until_s = 0;  // 0 for none
    bool muted = false;
    int64_t mute_until_s = 0;
};

struct UserModeration {
    std::vector<Sanction> sanctions;  // oldest first
    int64_t banned_until_s = 0;       // 0 when never banned; banned while it is in the future
    std::string ban_reason;
    int32_t bans = 0;            // every ban given (Arcturus counts its bans rows)
    int32_t calls_for_help = 0;  // tickets the user opened (Arcturus's cfh_send)

    const Sanction* last() const { return sanctions.empty() ? nullptr : &sanctions.back(); }
    bool banned(int64_t now_s) const { return banned_until_s > now_s; }
};

// The user's, made the first time it is asked for (User::module_state, hotel/common/states.hpp).
inline UserModeration& moderation_of(User& u) { return u.module_state<UserModeration>(); }
inline const UserModeration& moderation_of(const User& u) { return u.module_state<UserModeration>(); }

}  // namespace hotel
