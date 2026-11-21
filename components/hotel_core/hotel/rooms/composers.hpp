// Outgoing packets for being in a room, as Arcturus's composers write them.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "hotel/common/text.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

// A height as Arcturus sends it: Java's toString of a double, so 0 is "0.0".
inline std::string height_string(int32_t z) { return std::to_string(z) + ".0"; }

// Answer to GetGuestRoom, and part of entering (Arcturus's RoomDataComposer). No room here is public, in a group, promoted or staff
// picked, so their fields are never written; nobody but the owner has rights.
class RoomDataComposer : public Composer {
public:
    RoomDataComposer(const Room& room, const User& viewer, bool room_forward, bool enter_room)
        : Composer(packets::out::ROOM_DATA), room_(room), viewer_(viewer), forward_(room_forward), enter_(enter_room) {}
protected:
    void body(Writer& w) const override {
        const User* owner = g_users.find_by_id(room_.owner_id);
        w.boolean(enter_).i32(room_.id).str(room_.name).i32(room_.owner_id).str(owner ? std::string_view{owner->username()} : "");
        w.i32(int32_t(room_.state)).i32(room_.user_count()).i32(room_.users_max).str(room_.description);
        w.i32(room_.trade_mode).i32(room_.score).i32(2).i32(room_.category);  // 2: Arcturus's "top rated room rank"
        w.i32(int32_t(room_.tags.size()));
        for (const std::string& t : room_.tags) w.str(t);
        w.i32(8 | (room_.allow_pets ? 16 : 0));  // a guest room
        w.boolean(forward_).boolean(false).boolean(false).boolean(false);  // staff picked, group member, muted
        w.i32(room_.mute_option).i32(room_.kick_option).i32(room_.ban_option);
        w.boolean(room_.owner_id == viewer_.id);  // has rights: the mute-all button
        w.i32(room_.chat_mode).i32(room_.chat_weight).i32(room_.chat_speed).i32(room_.chat_distance).i32(room_.chat_protection);
    }
private:
    const Room& room_;
    const User& viewer_;
    bool forward_, enter_;
};

// The room's model name and id: Nitro's RoomReady, which makes it ask for the rest (Arcturus's RoomModelComposer).
class RoomReadyComposer : public Composer {
public:
    RoomReadyComposer(std::string_view model, int32_t room_id) : Composer(packets::out::ROOM_READY), model_(model), id_(room_id) {}
protected:
    void body(Writer& w) const override { w.str(model_).i32(id_); }
private:
    std::string_view model_;
    int32_t id_;
};

class RoomPaintComposer : public Composer {
public:
    RoomPaintComposer(std::string_view type, std::string_view value)
        : Composer(packets::out::ROOM_PAINT), type_(type), value_(value) {}
protected:
    void body(Writer& w) const override { w.str(type_).str(value_); }
private:
    std::string_view type_, value_;
};

class RoomRightsComposer : public Composer {
public:
    explicit RoomRightsComposer(int32_t level) : Composer(packets::out::ROOM_RIGHTS), level_(level) {}
protected:
    void body(Writer& w) const override { w.i32(level_); }
private:
    int32_t level_;
};

// The users with rights in the room: none here (rights are not given yet).
class RoomRightsListComposer : public Composer {
public:
    explicit RoomRightsListComposer(int32_t room_id) : Composer(packets::out::ROOM_RIGHTS_LIST), id_(room_id) {}
protected:
    void body(Writer& w) const override { w.i32(id_).i32(0); }
private:
    int32_t id_;
};

class RoomScoreComposer : public Composer {
public:
    RoomScoreComposer(int32_t score, bool can_vote) : Composer(packets::out::ROOM_SCORE), score_(score), can_vote_(can_vote) {}
protected:
    void body(Writer& w) const override { w.i32(score_).boolean(can_vote_); }
private:
    int32_t score_;
    bool can_vote_;
};

// No room is promoted: Arcturus's RoomPromotionMessageComposer for none.
class RoomEventComposer : public Composer {
public:
    RoomEventComposer() : Composer(packets::out::ROOM_EVENT) {}
protected:
    void body(Writer& w) const override { w.i32(-1).i32(-1).str("").i32(0).i32(0).str("").str("").i32(0).i32(0).i32(0); }
};

// Doorbell answered, or nobody needed it (Arcturus's HideDoorbellComposer, with "").
class HideDoorbellComposer : public Composer {
public:
    HideDoorbellComposer() : Composer(packets::out::HIDE_DOORBELL) {}
protected:
    void body(Writer& w) const override { w.str(""); }
};

class RoomEnterErrorComposer : public Composer {
public:
    static constexpr int32_t FULL = 1;  // Arcturus's ROOM_ERROR_GUESTROOM_FULL
    explicit RoomEnterErrorComposer(int32_t code) : Composer(packets::out::ROOM_ENTER_ERROR), code_(code) {}
protected:
    void body(Writer& w) const override { w.i32(code_).str(""); }
private:
    int32_t code_;
};

class RoomAccessDeniedComposer : public Composer {
public:
    RoomAccessDeniedComposer() : Composer(packets::out::ROOM_ACCESS_DENIED) {}
protected:
    void body(Writer& w) const override { w.str(""); }
};

class GenericErrorComposer : public Composer {
public:
    static constexpr int32_t WRONG_PASSWORD = -100002;  // Arcturus's WRONG_PASSWORD_USED
    explicit GenericErrorComposer(int32_t code) : Composer(packets::out::GENERIC_ERROR), code_(code) {}
protected:
    void body(Writer& w) const override { w.i32(code_); }
private:
    int32_t code_;
};

// One short per tile, row by row (Arcturus's RoomRelativeMapComposer): 32767 where there is no tile, 64 * 256 on the door (nothing
// stacks there), the tile's height * 256 elsewhere.
class RoomRelativeMapComposer : public Composer {
public:
    explicit RoomRelativeMapComposer(const RoomModel& m) : Composer(packets::out::ROOM_RELATIVE_MAP), m_(m) {}
protected:
    void body(Writer& w) const override {
        w.i32(m_.width()).i32(m_.width() * m_.height());
        for (int32_t y = 0; y < m_.height(); y++)
            for (int32_t x = 0; x < m_.width(); x++) {
                const int32_t h = m_.tile_height(x, y);
                w.i16(m_.is_door(x, y) ? int16_t(64 * 256) : h < 0 ? int16_t(32767) : int16_t(h * 256));
            }
    }
private:
    const RoomModel& m_;
};

// The heightmap itself (Arcturus's RoomHeightMapComposer, Nitro's FloorHeightMap).
class RoomHeightMapComposer : public Composer {
public:
    RoomHeightMapComposer(const RoomModel& m, int32_t wall_height)
        : Composer(packets::out::ROOM_HEIGHT_MAP), m_(m), wall_height_(wall_height) {}
protected:
    void body(Writer& w) const override { w.boolean(true).i32(wall_height_).str(m_.heightmap()); }
private:
    const RoomModel& m_;
    int32_t wall_height_;
};

namespace detail {
inline void write_room_user(Writer& w, const RoomUnit& u) {
    const User& user = *u.user;
    w.i32(user.id).str(user.username()).str(user.motto()).str(user.look()).i32(u.id).i32(u.x).i32(u.y).str(height_string(u.z));
    w.i32(u.body_rotation).i32(1).str(user.gender());
    w.i32(-1).i32(-1).str("").str("");  // no group
    w.i32(user.achievement_score).boolean(true);
}
// From the tile the unit is stepping from, with "mv" to where it is going (Arcturus's RoomUserStatusComposer).
inline void write_unit_status(Writer& w, const RoomUnit& u) {
    w.i32(u.id).i32(u.prev_x).i32(u.prev_y).str(height_string(u.prev_z)).i32(u.head_rotation).i32(u.body_rotation);
    std::string status = "/flatctrl " + std::to_string(u.rights_level) + "/";
    if (u.sitting) status += "sit 0.5/";
    if (u.moving) status += "mv " + std::to_string(u.x) + "," + std::to_string(u.y) + "," + height_string(u.z) + "/";
    if (u.sign) status += "sign " + std::to_string(*u.sign) + "/";
    w.str(status);
}
}  // namespace detail

// Users in the room (Arcturus's RoomUsersComposer): the given units, or none (the room's bots, of which there are none).
class RoomUsersComposer : public Composer {
public:
    explicit RoomUsersComposer(std::span<const RoomUnit> units) : Composer(packets::out::ROOM_USERS), units_(units) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(units_.size()));
        for (const RoomUnit& u : units_) detail::write_room_user(w, u);
    }
private:
    std::span<const RoomUnit> units_;
};

class RoomUserStatusComposer : public Composer {
public:
    explicit RoomUserStatusComposer(std::span<const RoomUnit> units) : Composer(packets::out::ROOM_USER_STATUS), units_(units) {}
    // Only the units at these indices of units: a tick's updated ones.
    RoomUserStatusComposer(std::span<const RoomUnit> units, std::span<const uint16_t> only)
        : Composer(packets::out::ROOM_USER_STATUS), units_(units), only_(only), filtered_(true) {}
protected:
    void body(Writer& w) const override {
        if (!filtered_) {
            w.i32(int32_t(units_.size()));
            for (const RoomUnit& u : units_) detail::write_unit_status(w, u);
            return;
        }
        w.i32(int32_t(only_.size()));
        for (const uint16_t i : only_) detail::write_unit_status(w, units_[i]);
    }
private:
    std::span<const RoomUnit> units_;
    std::span<const uint16_t> only_;
    bool filtered_ = false;
};

class RoomUserRemoveComposer : public Composer {
public:
    explicit RoomUserRemoveComposer(int32_t unit_id) : Composer(packets::out::ROOM_USER_REMOVE), id_(unit_id) {}
protected:
    void body(Writer& w) const override { w.str(std::to_string(id_)); }
private:
    int32_t id_;
};

class RoomUserEffectComposer : public Composer {
public:
    RoomUserEffectComposer(int32_t unit_id, int32_t effect) : Composer(packets::out::ROOM_USER_EFFECT), id_(unit_id), effect_(effect) {}
protected:
    void body(Writer& w) const override { w.i32(id_).i32(effect_).i32(0); }
private:
    int32_t id_, effect_;
};

// Group badges of the users in the room: none, there are no groups.
class RoomUsersGuildBadgesComposer : public Composer {
public:
    RoomUsersGuildBadgesComposer() : Composer(packets::out::ROOM_USERS_GUILD_BADGES) {}
protected:
    void body(Writer& w) const override { w.i32(0); }
};

class RoomPaneComposer : public Composer {
public:
    RoomPaneComposer(int32_t room_id, bool owner) : Composer(packets::out::ROOM_PANE), id_(room_id), owner_(owner) {}
protected:
    void body(Writer& w) const override { w.i32(id_).boolean(owner_); }
private:
    int32_t id_;
    bool owner_;
};

class RoomThicknessComposer : public Composer {
public:
    explicit RoomThicknessComposer(const Room& r) : Composer(packets::out::ROOM_THICKNESS), r_(r) {}
protected:
    void body(Writer& w) const override { w.boolean(r_.hide_wall).i32(r_.wall_thickness).i32(r_.floor_thickness); }
private:
    const Room& r_;
};

// The room's wall and floor items, with their owners' names: none yet, there is no furniture.
class RoomWallItemsComposer : public Composer {
public:
    RoomWallItemsComposer() : Composer(packets::out::ROOM_WALL_ITEMS) {}
protected:
    void body(Writer& w) const override { w.i32(0).i32(0); }
};
class RoomFloorItemsComposer : public Composer {
public:
    RoomFloorItemsComposer() : Composer(packets::out::ROOM_FLOOR_ITEMS) {}
protected:
    void body(Writer& w) const override { w.i32(0).i32(0); }
};

// Talk, shout or whisper, by the header (Arcturus's RoomChatMessage.serialize): no links in it.
class RoomChatComposer : public Composer {
public:
    RoomChatComposer(uint16_t header, int32_t unit_id, std::string_view message, int32_t emotion, int32_t bubble)
        : Composer(header), id_(unit_id), message_(message), emotion_(emotion), bubble_(bubble) {}
protected:
    void body(Writer& w) const override {
        w.i32(id_).str(message_).i32(emotion_).i32(bubble_).i32(0).i32(int32_t(text::chars(message_)));
    }
private:
    int32_t id_;
    std::string_view message_;
    int32_t emotion_, bubble_;
};

// Two ints: a unit and a value. Typing (1 or 0), dancing (the dance), an action (Arcturus's RoomUserAction).
class RoomUnitValueComposer : public Composer {
public:
    RoomUnitValueComposer(uint16_t header, int32_t unit_id, int32_t value) : Composer(header), id_(unit_id), value_(value) {}
protected:
    void body(Writer& w) const override { w.i32(id_).i32(value_); }
private:
    int32_t id_, value_;
};

class RoomUnitIdleComposer : public Composer {
public:
    RoomUnitIdleComposer(int32_t unit_id, bool idle) : Composer(packets::out::ROOM_UNIT_IDLE), id_(unit_id), idle_(idle) {}
protected:
    void body(Writer& w) const override { w.i32(id_).boolean(idle_); }
private:
    int32_t id_;
    bool idle_;
};

// A user's name over their head, as Arcturus's RoomUserNameChangedComposer: with the rank's prefix around a ranked user's chat.
class RoomUserNameChangedComposer : public Composer {
public:
    RoomUserNameChangedComposer(int32_t user_id, int32_t unit_id, std::string name)
        : Composer(packets::out::ROOM_USER_NAME_CHANGED), user_id_(user_id), unit_id_(unit_id), name_(std::move(name)) {}
protected:
    void body(Writer& w) const override { w.i32(user_id_).i32(unit_id_).str(name_); }
private:
    int32_t user_id_, unit_id_;
    std::string name_;
};

// One int: FloodCounter and MutedWhisper both carry the seconds of mute left.
class SecondsComposer : public Composer {
public:
    SecondsComposer(uint16_t header, int32_t seconds) : Composer(header), seconds_(seconds) {}
protected:
    void body(Writer& w) const override { w.i32(seconds_); }
private:
    int32_t seconds_;
};

}  // namespace hotel
