// A user's Habbo Club history: every period they have had, kept in RAM like the rest of the inventory. Arcturus keeps these as
// users_subscriptions rows of type HABBO_CLUB. Times are seconds on core::now_us()'s clock, not Unix time: nothing here outlives a
// restart anyway.
#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace hotel::inventory {

struct ClubPeriod {
    int64_t start_s;
    int64_t duration_s;
    bool active = true;  // false once it has run out or been removed

    int64_t remaining_s(int64_t now_s) const { return start_s + duration_s - now_s; }
};

class ClubComponent {
public:
    // The period the user is in now, or nullptr (Arcturus's getSubscription).
    const ClubPeriod* current(int64_t now_s) const {
        for (const ClubPeriod& p : periods_)
            if (p.active && p.remaining_s(now_s) > 0) return &p;
        return nullptr;
    }
    bool active(int64_t now_s) const { return current(now_s) != nullptr; }

    // Extends the current period by seconds, or starts a new one now. seconds > 0.
    void add(int64_t seconds, int64_t now_s) {
        if (ClubPeriod* p = find_current(now_s))
            p->duration_s += seconds;
        else
            periods_.push_back({now_s, seconds});
    }

    // Takes seconds off the current period, or all that is left of it when seconds < 0. False when there is no current period.
    bool remove(int64_t seconds, int64_t now_s) {
        ClubPeriod* p = find_current(now_s);
        if (!p) return false;
        p->duration_s -= seconds < 0 ? p->remaining_s(now_s) : std::min(seconds, p->remaining_s(now_s));
        if (p->remaining_s(now_s) <= 0) p->active = false;
        return true;
    }

    // Marks the periods that have run out. True when one did now (Arcturus's scheduler, then onExpired).
    bool expire(int64_t now_s) {
        bool any = false;
        for (ClubPeriod& p : periods_) {
            if (p.active && p.remaining_s(now_s) <= 0) {
                p.active = false;
                any = true;
            }
        }
        return any;
    }

    // Seconds of club used so far, over every period (getPastTimeAsClub).
    int64_t past_s(int64_t now_s) const {
        int64_t total = 0;
        for (const ClubPeriod& p : periods_) total += p.duration_s - std::max<int64_t>(p.remaining_s(now_s), 0);
        return total;
    }

    std::span<const ClubPeriod> periods() const { return periods_; }

private:
    ClubPeriod* find_current(int64_t now_s) { return const_cast<ClubPeriod*>(std::as_const(*this).current(now_s)); }

    std::vector<ClubPeriod> periods_;
};

}  // namespace hotel::inventory
