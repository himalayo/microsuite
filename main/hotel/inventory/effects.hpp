#pragma once

#include <cstdint>
#include <unordered_map>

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

    // Adds the effect, or one more of it when the user already has it. The effect lives in effects_, so the pointer stays valid for
    // the component's lifetime (unordered_map never moves its elements).
    UserEffect* create_effect(int32_t effect_id, int32_t duration) {
        auto [it, added] = effects_.try_emplace(effect_id, UserEffect{.effect = effect_id, .duration = duration});
        UserEffect& eff = it->second;
        if (!added && eff.total <= 99) eff.total++;
        notify(eff);
        return &eff;
    }

    // Stores a copy of the effect, unless the user already has it, and tells the client.
    bool add_effect(const UserEffect& effect) {
        auto [it, added] = effects_.try_emplace(effect.effect, effect);
        return notify(it->second);
    }

private:
    // False when the user is offline; the effect is kept either way.
    bool notify(const UserEffect& effect);

    std::unordered_map<int32_t, UserEffect> effects_{};
    User& owner_;
};
}  // namespace hotel::inventory
