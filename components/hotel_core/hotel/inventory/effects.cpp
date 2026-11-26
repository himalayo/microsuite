#include "hotel/inventory/effects.hpp"

#include <algorithm>
#include <cstdint>

#include "hotel/users/users.hpp"

namespace hotel::inventory {

const UserEffect& UserEffectComponent::create_effect(int32_t effect_id, int32_t duration) {
    UserEffect* eff = find_mutable(effect_id);
    if (eff) {
        if (eff->total < MAX_TOTAL) eff->total++;
    } else {
        eff = &effects_.emplace_back(UserEffect{.effect = effect_id, .duration = duration});
    }
    owner_.mark_saved();
    return *eff;
}

bool UserEffectComponent::activate(int32_t effect_id, int64_t now_s) {
    UserEffect* e = find_mutable(effect_id);
    if (!e) return false;
    if (e->permanent()) return true;
    if (e->activated() && now_s - *e->activated_s >= e->duration) {  // Arcturus's isRemaining: the one in use has run out
        e->activated_s.reset();
        e->total--;
        owner_.mark_saved();
    }
    if (e->total <= 0) return false;
    // Arcturus starts the one in use over on every activation; Nitro only asks to activate one that is not, so it is left running.
    if (!e->activated()) {
        e->activated_s = now_s;
        owner_.mark_saved();
    }
    return true;
}

int64_t UserEffectComponent::seconds_left(const UserEffect& e, int64_t now_s) {
    // Arcturus's remainingTime is now - activation + duration, which grows as the effect is worn: here it counts down.
    if (e.permanent()) return INT32_MAX;
    return e.activated() ? std::max<int64_t>(0, *e.activated_s + e.duration - now_s) : e.duration;
}

}  // namespace hotel::inventory
