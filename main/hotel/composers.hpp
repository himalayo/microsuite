// Outgoing packets. Each one is a Composer subclass that writes its fields in body().
#pragma once

#include <cstdint>
#include <limits>

#include "hotel/codec.hpp"
#include "hotel/packets.hpp"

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
