// Outgoing packets. Each one is a Composer subclass that writes its fields in body().
#pragma once

#include <cstdint>
#include <limits>
#include <span>

#include "core/clock.hpp"
#include "hotel/codec.hpp"
#include "hotel/packets.hpp"
#include "hotel/inventory/effects.hpp"

namespace hotel {

class Composer {
public:
    explicit Composer(uint16_t header) : header_(header) {}
    virtual ~Composer() = default;

    bool compose(Writer& w) const {
        w.begin(header_);
        body(w);
        w.end();
        return w.ok();
    }

protected:
    virtual void body(Writer&) const {}

private:
    uint16_t header_;
};

class SecureLoginOKComposer : public Composer {
public:
    SecureLoginOKComposer() : Composer(packets::out::SECURE_LOGIN_OK) {}
};

class UserHomeRoomComposer : public Composer {
public:
    UserHomeRoomComposer(int32_t home_room, int32_t room_to_enter)
        : Composer(packets::out::USER_HOME_ROOM), home_room_(home_room), room_to_enter_(room_to_enter) {}
protected:
    void body(Writer& w) const override { w.i32(home_room_).i32(room_to_enter_); }
private:
    int32_t home_room_ = -1;
    int32_t room_to_enter_ = 0;
};

class UserEffectsListComposer : public Composer {
public:
    UserEffectsListComposer(std::span<const inventory::UserEffect> effects)
        : Composer(packets::out::USER_EFFECTS_LIST), effects_(effects) {}
protected:
    void body(Writer& w) const override {
        if (effects_.empty())
        {
            w.i32(0);
            return;
        }
        w.i32(effects_.size());
        for (const inventory::UserEffect& eff : effects_) {
            w.i32(eff.effect).i32(0).i32(eff.duration > 0 ? eff.duration : std::numeric_limits<int32_t>::max()).i32(eff.duration > 0 ? (eff.total - (eff.enabled ? 1 : 0)) : 0);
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

class EffectsListAddComposer : public Composer {
public:
    EffectsListAddComposer(int32_t effect_id, int32_t duration)
        : Composer(packets::out::EFFECTS_LIST_ADD), effect_id_(effect_id), duration_(duration) {}
protected:
    void body(Writer& w) const override {
        w.i32(effect_id_).i32(0).i32(duration_ > 0 ? duration_ : std::numeric_limits<int>::max()).boolean(duration_ <= 0);
    }
private:
    int32_t effect_id_ = 0;
    int32_t duration_ = 86400;
};

}  // namespace hotel
