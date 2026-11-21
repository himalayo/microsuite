// Outgoing packets about the inventory: effects, clothing, badges and new items.
#pragma once

#include <cstdint>
#include <limits>
#include <span>
#include <string>

#include "core/clock.hpp"
#include "hotel/inventory/badges.hpp"
#include "hotel/inventory/effects.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

class UserEffectsListComposer : public Composer {
public:
    UserEffectsListComposer(std::span<const inventory::UserEffect> effects)
        : Composer(packets::out::USER_EFFECTS_LIST), effects_(effects) {}
protected:
    void body(Writer& w) const override {
        if (effects_.empty()) {
            w.i32(0);
            return;
        }
        w.i32(effects_.size());
        for (const inventory::UserEffect& eff : effects_) {
            w.i32(eff.effect)
                .i32(0)
                .i32(eff.duration > 0 ? eff.duration : std::numeric_limits<int32_t>::max())
                .i32(eff.duration > 0 ? (eff.total - (eff.enabled ? 1 : 0)) : 0);
            if (!eff.enabled && eff.duration > 0)
                w.i32(0);
            else
                w.i32(eff.duration > 0 ? ((core::now_us() / 1000000) - eff.activation_timestamp) + eff.duration : 0);
            w.boolean(eff.duration <= 0);
        }
    }
private:
    std::span<const inventory::UserEffect> effects_;
};

// The figure sets the user may wear, and the names of the clothing they came from.
class UserClothesComposer : public Composer {
public:
    UserClothesComposer(std::span<const int32_t> set_ids, std::span<const std::string> names)
        : Composer(packets::out::USER_CLOTHES), set_ids_(set_ids), names_(names) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(set_ids_.size()));
        for (int32_t id : set_ids_) w.i32(id);
        w.i32(int32_t(names_.size()));
        for (const std::string& name : names_) w.str(name);
    }
private:
    std::span<const int32_t> set_ids_;
    std::span<const std::string> names_;
};

// [int32 badge id][str badge code]: a badge the user did not have.
class AddUserBadgeComposer : public Composer {
public:
    explicit AddUserBadgeComposer(const inventory::Badge& b) : Composer(packets::out::ADD_USER_BADGE), id_(b.id), code_(b.code) {}

protected:
    void body(Writer& w) const override { w.i32(id_).str(code_); }

private:
    int32_t id_;
    std::string code_;
};

// Items to mark as new in the inventory: [int32 1][int32 category][int32 1][int32 id], for one item.
class AddHabboItemComposer : public Composer {
public:
    static constexpr int32_t CATEGORY_BADGE = 4;

    AddHabboItemComposer(int32_t category, int32_t id) : Composer(packets::out::ADD_HABBO_ITEM), category_(category), id_(id) {}

protected:
    void body(Writer& w) const override { w.i32(1).i32(category_).i32(1).i32(id_); }

private:
    int32_t category_;
    int32_t id_;
};

class EffectsListAddComposer : public Composer {
public:
    EffectsListAddComposer(int32_t effect_id, int32_t duration)
        : Composer(packets::out::EFFECTS_LIST_ADD), effect_id_(effect_id), duration_(duration) {}
protected:
    void body(Writer& w) const override {
        w.i32(effect_id_).i32(0).i32(duration_ > 0 ? duration_ : std::numeric_limits<int32_t>::max()).boolean(duration_ <= 0);
    }
private:
    int32_t effect_id_ = 0;
    int32_t duration_ = 86400;
};

}  // namespace hotel
