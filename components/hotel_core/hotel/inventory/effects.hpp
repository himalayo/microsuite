// The avatar effects a user has, kept in RAM and saved with the user (hotel/persist): Arcturus's EffectsComponent and its
// users_effects rows. An effect lasts its duration once activated, then one fewer is left; the user wears one at a time
// (selected), in every room they enter, until they choose none or it runs out. Every change marks the user changed::SAVED.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace hotel {
struct User;
}

namespace hotel::inventory {

struct UserEffect {
    int32_t effect = 0;
    int32_t duration = 86400;  // seconds each lasts once activated; 0 or less: for ever
    // When the one in use was activated, in seconds on core::now_us()'s clock (negative for one activated before this run), if one is.
    std::optional<int64_t> activated_s;
    int32_t total = 1;  // how many are left, the one in use included

    bool permanent() const { return duration <= 0; }
    bool activated() const { return activated_s.has_value(); }
};

class UserEffectComponent {
public:
    static constexpr int32_t DEFAULT_DURATION = 86400;
    static constexpr int32_t MAX_TOTAL = 100;  // Arcturus's createEffect adds one up to 100

    // owner is the User this component is a member of. Reading owner_ (never a copy of its fields) means changes to the user, such as
    // its id, are always seen here.
    explicit UserEffectComponent(User& owner) : owner_(owner) {}

    // The user's effect with this id, or nullptr. Valid until the next effect is added.
    const UserEffect* find(int32_t effect_id) const {
        auto it = std::ranges::find(effects_, effect_id, &UserEffect::effect);
        return it == effects_.end() ? nullptr : &*it;
    }

    // Every effect, in the order they were added, without copying them. Valid until the next effect is added.
    std::span<const UserEffect> effects() const { return effects_; }

    // Adds the effect, or one more of it when the user already has it (keeping its duration). Telling the client is add_effect's
    // (hotel/users/effects.hpp). Valid until the next effect is added.
    const UserEffect& create_effect(int32_t effect_id, int32_t duration = DEFAULT_DURATION);

    // Arcturus's activateEffect, for an effect the user has: the one in use runs out when its duration has passed, leaving one
    // fewer; then, while any are left, the next starts now. False, and nothing activated, when none is left.
    bool activate(int32_t effect_id, int64_t now_s);

    // Seconds until the one in use runs out, as RoomUnit effects count them: INT32_MAX for a permanent effect.
    static int64_t seconds_left(const UserEffect& e, int64_t now_s);

    // The effect worn in rooms, 0 for none: Arcturus's activatedEffect, kept only while the hotel runs.
    int32_t selected() const { return selected_; }
    void select(int32_t effect_id) { selected_ = effect_id; }

    // A saved effect (hotel/persist), unless the user has one with its id already. Marks nothing.
    void restore(const UserEffect& effect) {
        if (!find(effect.effect)) effects_.push_back(effect);
    }

private:
    UserEffect* find_mutable(int32_t effect_id) {
        auto it = std::ranges::find(effects_, effect_id, &UserEffect::effect);
        return it == effects_.end() ? nullptr : &*it;
    }

    std::vector<UserEffect> effects_;  // one entry per effect id
    int32_t selected_ = 0;
    User& owner_;
};

}  // namespace hotel::inventory
