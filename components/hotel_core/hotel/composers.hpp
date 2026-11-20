// Outgoing packets. Each one is a Composer subclass that writes its fields in body().
#pragma once

#include <cstdint>
#include <limits>
#include <span>
#include <string>

#include "core/clock.hpp"
#include "hotel/codec.hpp"
#include "hotel/packets.hpp"
#include "hotel/inventory/effects.hpp"
#include "hotel/users.hpp"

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

class NewUserIdentityComposer : public Composer {
public:
    NewUserIdentityComposer()
        : Composer(packets::out::NEW_USER_IDENTITY){}
protected:
    void body(Writer& w) const override {
        w.i32(1);
    }
};

class UserDataComposer : public Composer {
public:
    UserDataComposer(User& usr)
        : Composer(packets::out::USER_DATA), user_(usr) {}
protected:
    void body(Writer& w) const override {
        w.i32(user_.id).str(user_.username).str(user_.look).str(user_.gender).str(user_.motto).str(user_.username).boolean(false).i32(user_.respect_points_received).i32(user_.respect_points_to_give).i32(user_.pet_respect_points_to_give).boolean(false).str("01-01-1970 00:00:00").boolean(user_.allow_name_change).boolean(false);
    }
private:
    User& user_;
};

// [int32 club level][int32 security level][bool ambassador]
class UserPermissionsComposer : public Composer {
public:
    explicit UserPermissionsComposer(const User& usr) : Composer(packets::out::USER_PERMISSIONS), user_(usr) {}

protected:
    void body(Writer& w) const override {
        // Club level: Arcturus sends 2 with an active Habbo Club subscription, else 0. There are no subscriptions here.
        w.i32(0).i32(user_.rank->level).boolean(user_.rank->ambassador == Access::Yes);
    }

private:
    const User& user_;
};

class AvailabilityStatusMessageComposer : public Composer {
public:
    AvailabilityStatusMessageComposer()
        : Composer(packets::out::AVAILABILITY_STATUS_MESSAGE) {}
    AvailabilityStatusMessageComposer(bool is_open, bool is_shutting_down, bool is_authentic_habbo)
        : Composer(packets::out::AVAILABILITY_STATUS_MESSAGE), is_open_(is_open), is_shutting_down_(is_shutting_down), is_authentic_habbo_(is_authentic_habbo) {}
protected:
    void body(Writer& w) const override {
        w.boolean(is_open_).boolean(is_shutting_down_).boolean(is_authentic_habbo_);
    }
private:
    bool is_open_ = true;
    bool is_shutting_down_ = false;
    bool is_authentic_habbo_ = true;
};

class PingComposer : public Composer {
public:
    PingComposer()
        : Composer(packets::out::PING) {}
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
