// A user's Habbo Club history: the periods they have had (the last core::MAX_CLUB_PERIODS), and how many of the monthly club gifts
// they have chosen. Kept in RAM like the rest of the inventory, and saved with the user (hotel/persist/persist.hpp): Arcturus keeps
// the periods as users_subscriptions rows of type HABBO_CLUB, and the gifts as users_settings.hc_gifts_claimed. Times are seconds
// on core::now_us()'s clock, as the rest of the hotel's; persistence saves them as Unix time.
#pragma once

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace hotel {
struct User;
}  // namespace hotel

namespace hotel::inventory {

struct ClubPeriod {
    int64_t start_s;
    int64_t duration_s;
    bool active = true;  // false once it has run out or been removed

    int64_t remaining_s(int64_t now_s) const { return start_s + duration_s - now_s; }
};

class ClubComponent {
public:
    // A club month, as Arcturus counts them: a gift, and a level of the VipHC achievement, for each one begun.
    static constexpr int64_t MONTH_S = 2678400;  // 31 days

    explicit ClubComponent(User& owner) : owner_(owner) {}

    // The period the user is in now, or nullptr (Arcturus's getSubscription).
    const ClubPeriod* current(int64_t now_s) const {
        for (const ClubPeriod& p : periods_)
            if (p.active && p.remaining_s(now_s) > 0) return &p;
        return nullptr;
    }
    bool active(int64_t now_s) const { return current(now_s) != nullptr; }

    // Extends the current period by seconds, or starts a new one now. seconds > 0.
    void add(int64_t seconds, int64_t now_s);
    // Takes seconds off the current period, or all that is left of it when seconds < 0. False when there is no current period.
    bool remove(int64_t seconds, int64_t now_s);
    // Marks the periods that have run out. True when one did now (Arcturus's scheduler, then onExpired).
    bool expire(int64_t now_s);

    // Seconds of club used so far, over every period (getPastTimeAsClub).
    int64_t past_s(int64_t now_s) const;
    // The club months begun so far.
    int32_t months(int64_t now_s) const { return int32_t((past_s(now_s) + MONTH_S - 1) / MONTH_S); }
    // Seconds until the next month begins (getTimeTillNextClubGift): a whole month before the first.
    int64_t until_next_month_s(int64_t now_s) const { return months(now_s) * MONTH_S - past_s(now_s); }

    // The monthly gifts not yet chosen (getRemainingClubGifts): one a month begun, less those chosen.
    int32_t gifts_left(int64_t now_s) const { return months(now_s) - gifts_claimed_; }
    int32_t gifts_claimed() const { return gifts_claimed_; }
    void claim_gift();

    std::span<const ClubPeriod> periods() const { return periods_; }

    // What was saved (hotel/persist). Marks nothing. A period past the limit pushes out the oldest.
    void restore(ClubPeriod p);
    void restore_gifts_claimed(int32_t n) { gifts_claimed_ = n; }

private:
    ClubPeriod* find_current(int64_t now_s) { return const_cast<ClubPeriod*>(std::as_const(*this).current(now_s)); }

    User& owner_;
    std::vector<ClubPeriod> periods_;
    int32_t gifts_claimed_ = 0;
};

}  // namespace hotel::inventory
