#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace hotel {
struct User;
}

namespace hotel::inventory {

struct UserEffect {
    int32_t effect;
    int32_t duration = 86400;
    int32_t activation_timestamp = -1;
    int32_t total = 1;
    bool enabled = false;
    bool is_rank_enable = false;
};

class UserEffectComponent {
public:
    // owner is the User this component is a member of. Reading owner_ (never a copy of its fields) means changes to the user, such as
    // its id, are always seen here.
    explicit UserEffectComponent(User& owner) : owner_(owner) {}

    UserEffect* create_effect(int32_t effect_id) { return create_effect(effect_id, 86400); }

    // The user's effect with this id, or nullptr.
    UserEffect* find(int32_t effect_id) {
        auto it = std::ranges::find(effects_, effect_id, &UserEffect::effect);
        return it == effects_.end() ? nullptr : &*it;
    }

    // Every effect, in the order they were added, without copying them. Valid until the next effect is added.
    std::span<const UserEffect> effects() const { return effects_; }

    // Adds the effect, or one more of it when the user already has it. The pointer is valid until the next effect is added: adding can
    // move the vector's elements.
    UserEffect* create_effect(int32_t effect_id, int32_t duration) {
        UserEffect* eff = find(effect_id);
        if (eff) {
            if (eff->total <= 99) eff->total++;
        } else {
            eff = &effects_.emplace_back(UserEffect{.effect = effect_id, .duration = duration});
        }
        notify(*eff);
        return eff;
    }

    // Stores a copy of the effect, unless the user already has it, and tells the client.
    bool add_effect(const UserEffect& effect) {
        UserEffect* eff = find(effect.effect);
        if (!eff) eff = &effects_.emplace_back(effect);
        return notify(*eff);
    }

private:
    // False when the user is offline; the effect is kept either way.
    bool notify(const UserEffect& effect);

    std::vector<UserEffect> effects_;  // one entry per effect id
    User& owner_;
};
}  // namespace hotel::inventory
