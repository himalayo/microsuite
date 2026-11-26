#include "hotel/inventory/club.hpp"

#include <algorithm>

#include "core/config.hpp"
#include "hotel/users/users.hpp"

namespace hotel::inventory {

void ClubComponent::add(int64_t seconds, int64_t now_s) {
    if (ClubPeriod* p = find_current(now_s))
        p->duration_s += seconds;
    else
        restore({now_s, seconds});
    owner_.mark_saved();
}

bool ClubComponent::remove(int64_t seconds, int64_t now_s) {
    ClubPeriod* p = find_current(now_s);
    if (!p) return false;
    p->duration_s -= seconds < 0 ? p->remaining_s(now_s) : std::min(seconds, p->remaining_s(now_s));
    if (p->remaining_s(now_s) <= 0) p->active = false;
    owner_.mark_saved();
    return true;
}

bool ClubComponent::expire(int64_t now_s) {
    bool any = false;
    for (ClubPeriod& p : periods_) {
        if (p.active && p.remaining_s(now_s) <= 0) {
            p.active = false;
            any = true;
        }
    }
    if (any) owner_.mark_saved();
    return any;
}

int64_t ClubComponent::past_s(int64_t now_s) const {
    int64_t total = 0;
    for (const ClubPeriod& p : periods_) total += p.duration_s - std::max<int64_t>(p.remaining_s(now_s), 0);
    return total;
}

void ClubComponent::claim_gift() {
    gifts_claimed_++;
    owner_.mark_saved();
}

// Past the limit the oldest goes, which has run out: only one period is current.
void ClubComponent::restore(ClubPeriod p) {
    if (periods_.size() >= core::MAX_CLUB_PERIODS) periods_.erase(periods_.begin());
    periods_.push_back(p);
}

}  // namespace hotel::inventory
