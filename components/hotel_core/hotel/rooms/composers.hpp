// Outgoing packets for being in a room, as Arcturus's composers write them.
#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "hotel/common/java.hpp"
#include "hotel/common/text.hpp"
#include "hotel/rooms/group_view.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

// A height as Arcturus sends it: Java's toString of a double, so 0 is "0.0".
inline std::string height_string(double z) { return java::double_string(z); }

// Answer to GetGuestRoom, and part of entering (Arcturus's RoomDataComposer). No room here is public or promoted, so their fields
// are never written; a room's group (hotel/groups/) is.
class RoomDataComposer : public Composer {
public:
    RoomDataComposer(const Room& room, const User& viewer, bool room_forward, bool enter_room)
        : Composer(packets::out::ROOM_DATA), room_(room), viewer_(viewer), forward_(room_forward), enter_(enter_room) {}
protected:
    void body(Writer& w) const override {
        w.boolean(enter_).i32(room_.id).str(room_.name).i32(room_.owner_id).str(room_.owner_name);
        w.i32(int32_t(room_.state)).i32(room_.user_count()).i32(room_.users_max).str(room_.description);
        w.i32(room_.trade_mode).i32(room_.score).i32(2).i32(room_.category);  // 2: Arcturus's "top rated room rank"
        w.i32(int32_t(room_.tags.size()));
        for (const std::string& t : room_.tags) w.str(t);
        w.i32((room_.group ? 2 : 0) | 8 | (room_.allow_pets ? 16 : 0));  // a guest room
        if (room_.group) w.i32(room_.group->id).str(room_.group->name).str(room_.group->badge);
        // staff picked, a member of its group (or one who asked to be, as Arcturus's getGuildMember), muted
        w.boolean(forward_).boolean(room_.staff_pick).boolean(room_.group && room_.group->listed(viewer_.id)).boolean(room_.muted);
        w.i32(room_.mute_option).i32(room_.kick_option).i32(room_.ban_option);
        w.boolean(has_rights(room_, viewer_));  // the mute-all button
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

// [int32 level] in Nitro v1; WIN63's YouAreController names the room first.
class RoomRightsComposer : public Composer {
public:
    RoomRightsComposer(int32_t room_id, int32_t level) : Composer(packets::out::ROOM_RIGHTS), room_id_(room_id), level_(level) {}
protected:
    void body(Writer& w) const override {
        if (w.revision() == Revision::Win63) w.i32(room_id_);
        w.i32(level_);
    }
private:
    int32_t room_id_, level_;
};

// Empty in Nitro v1; WIN63 names the room ([int32 room]): ROOM_OPEN (OpenConnection) and ROOM_OWNER (YouAreOwner).
class RoomIdOnWin63Composer : public Composer {
public:
    RoomIdOnWin63Composer(uint16_t header, int32_t room_id) : Composer(header), room_id_(room_id) {}
protected:
    void body(Writer& w) const override {
        if (w.revision() == Revision::Win63) w.i32(room_id_);
    }
private:
    int32_t room_id_;
};

// [int32 room][int32 n]([int32 user][str name])*: the users with rights in the room (Arcturus's RoomRightsListComposer), those the
// hotel still knows.
class RoomRightsListComposer : public Composer {
public:
    RoomRightsListComposer(const Room& room, const UserStore& users) : Composer(packets::out::ROOM_RIGHTS_LIST), room_(room), users_(users) {}
protected:
    void body(Writer& w) const override {
        const auto known = [&](int32_t id) { return users_.find_by_id(id) != nullptr; };
        w.i32(room_.id).i32(int32_t(std::ranges::count_if(room_.rights, known)));
        for (const int32_t id : room_.rights)
            if (const User* u = users_.find_by_id(id)) w.i32(id).str(u->username());
    }
private:
    const Room& room_;
    const UserStore& users_;
};

// [int32 room][int32 user][str name] Arcturus's RoomAddRightsListComposer, to the room: someone was given rights.
class RoomRightsAddedComposer : public Composer {
public:
    RoomRightsAddedComposer(int32_t room_id, int32_t user_id, std::string_view name)
        : Composer(packets::out::ROOM_RIGHTS_LIST_ADD), room_(room_id), user_(user_id), name_(name) {}
protected:
    void body(Writer& w) const override { w.i32(room_).i32(user_).str(name_); }
private:
    int32_t room_, user_;
    std::string_view name_;
};

// [int32 room]
class RoomIdComposer : public Composer {
public:
    RoomIdComposer(uint16_t header, int32_t room_id) : Composer(header), room_(room_id) {}
protected:
    void body(Writer& w) const override { w.i32(room_); }
private:
    int32_t room_;
};

// [int32 room][int32 user]: Arcturus's RoomRemoveRightsListComposer (someone's rights taken) and RoomUserUnbannedComposer.
class RoomUserIdComposer : public Composer {
public:
    RoomUserIdComposer(uint16_t header, int32_t room_id, int32_t user_id) : Composer(header), room_(room_id), user_(user_id) {}
protected:
    void body(Writer& w) const override { w.i32(room_).i32(user_); }
private:
    int32_t room_, user_;
};

// [int32 room][int32 n]([int32 user][str name])*: the bans still running (Arcturus's RoomBannedUsersComposer, not sent with none).
class RoomBanListComposer : public Composer {
public:
    RoomBanListComposer(const Room& room, int64_t now_s) : Composer(packets::out::ROOM_BAN_LIST), room_(room), now_s_(now_s) {}
protected:
    void body(Writer& w) const override {
        const auto running = [&](const Room::Ban& b) { return b.end_s > now_s_; };
        w.i32(room_.id).i32(int32_t(std::ranges::count_if(room_.bans, running)));
        for (const Room::Ban& b : room_.bans)
            if (running(b)) w.i32(b.user_id).str(b.username);
    }
private:
    const Room& room_;
    int64_t now_s_;
};

// [str name]: Arcturus's DoorbellAddUserComposer. To those with rights in the room, the name of someone at the door; to the one
// ringing, "" (waiting for an answer).
class DoorbellComposer : public Composer {
public:
    explicit DoorbellComposer(std::string_view name) : Composer(packets::out::DOORBELL), name_(name) {}
protected:
    void body(Writer& w) const override { w.str(name_); }
private:
    std::string_view name_;
};

// [int32 unit][str look][str gender][str motto][int32 achievement score] Arcturus's RoomUserDataComposer: a user's looks or score
// changed, to the room.
class RoomUserDataComposer : public Composer {
public:
    RoomUserDataComposer(int32_t unit_id, const User& u) : Composer(packets::out::ROOM_USER_DATA), unit_(unit_id), user_(u) {}
protected:
    void body(Writer& w) const override {
        w.i32(unit_).str(user_.look()).str(user_.gender()).str(user_.motto()).i32(user_.achievement_score());
    }
private:
    int32_t unit_;
    const User& user_;
};

// [bool] Arcturus's RoomMutedComposer: whether the room is muted.
class RoomMutedComposer : public Composer {
public:
    explicit RoomMutedComposer(bool muted) : Composer(packets::out::ROOM_MUTED), muted_(muted) {}
protected:
    void body(Writer& w) const override { w.boolean(muted_); }
private:
    bool muted_;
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

// [str name] Arcturus's HideDoorbellComposer: to the one let in, with "" (the doorbell answered, or nobody needed it), and to those in
// the room with the name of one no longer waiting at it. WIN63's FlatAccessible names the room first.
class HideDoorbellComposer : public Composer {
public:
    explicit HideDoorbellComposer(int32_t room_id, std::string_view name = "")
        : Composer(packets::out::HIDE_DOORBELL), room_id_(room_id), name_(name) {}
protected:
    void body(Writer& w) const override {
        if (w.revision() == Revision::Win63) w.i32(room_id_);
        w.str(name_);
    }
private:
    int32_t room_id_;
    std::string_view name_;
};

// [str link] Arcturus's NuxAlertComposer (Nitro's InClientLink): a link the client follows, such as a help bubble.
class InClientLinkComposer : public Composer {
public:
    explicit InClientLinkComposer(std::string_view link) : Composer(packets::out::IN_CLIENT_LINK), link_(link) {}
protected:
    void body(Writer& w) const override { w.str(link_); }
private:
    std::string_view link_;
};

class RoomEnterErrorComposer : public Composer {
public:
    static constexpr int32_t FULL = 1;    // Arcturus's ROOM_ERROR_GUESTROOM_FULL
    static constexpr int32_t BANNED = 4;  // ROOM_ERROR_BANNED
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
    static constexpr int32_t KICKED = 4008;             // KICKED_OUT_OF_THE_ROOM
    explicit GenericErrorComposer(int32_t code) : Composer(packets::out::GENERIC_ERROR), code_(code) {}
protected:
    void body(Writer& w) const override { w.i32(code_); }
private:
    int32_t code_;
};

// [int32 x][int32 y][int32 direction]: the door, for the floor plan editor (Arcturus's FloorPlanEditorDoorSettingsComposer), and in
// WIN63 also as a room is entered (Habbo's RoomEntryTile).
class RoomEntryTileComposer : public Composer {
public:
    explicit RoomEntryTileComposer(const RoomModel& m) : Composer(packets::out::ROOM_ENTRY_TILE), m_(m) {}
protected:
    void body(Writer& w) const override { w.i32(m_.door_x()).i32(m_.door_y()).i32(m_.door_direction()); }
private:
    const RoomModel& m_;
};

// [int32 n]([str name][str alias])*: the furniture aliases WIN63's client asks for at login. The hotel has none; Nitro v1 asks with
// the header Arcturus reads as the room's heightmap request (on_furniture_aliases).
class FurnitureAliasesComposer : public Composer {
public:
    FurnitureAliasesComposer() : Composer(packets::out::FURNITURE_ALIASES) {}
protected:
    void body(Writer& w) const override { w.i32(0); }
};

// The heightmap itself (Arcturus's RoomHeightMapComposer, Nitro's FloorHeightMap).
class RoomHeightMapComposer : public Composer {
public:
    RoomHeightMapComposer(const RoomModel& m, int32_t wall_height)
        : Composer(packets::out::ROOM_HEIGHT_MAP), m_(m), wall_height_(wall_height) {}
protected:
    void body(Writer& w) const override {
        w.boolean(true).i32(wall_height_).str(m_.heightmap());
        // WIN63's FloorHeightMap goes on: the hidden areas (none: the hotel has no area hide furni), and where the camera starts,
        // on the door, as turbo-cloud starts it.
        if (w.revision() == Revision::Win63) w.i32(0).i32(m_.door_x()).i32(m_.door_y()).f32(float(m_.door_z()));
    }
private:
    const RoomModel& m_;
    int32_t wall_height_;
};

namespace detail {
inline void write_room_user(Writer& w, const RoomUnit& u) {
    const User& user = *u.user;
    w.i32(user.id).str(user.username()).str(user.motto()).str(user.look()).i32(u.id).i32(u.x).i32(u.y).str(height_string(u.z));
    w.i32(u.body_rotation).i32(1).str(user.gender());
    // The group whose badge they wear: Arcturus's RoomUsersComposer sends its id twice to a room, and 1 as the second to the user
    // alone, which Nitro reads as the group's status and does nothing with: the id both times.
    const GroupView* g = user.favourite_group;
    w.i32(g ? g->id : -1).i32(g ? g->id : -1).str(g ? g->name : "").str("");
    w.i32(user.achievement_score()).boolean(true);
    if (w.revision() == Revision::Win63) w.i32(-1);  // badgesRank: none (turbo-cloud's BadgeRanks.NONE)
}
// From the tile the unit is stepping from, with "mv" to where it is going (Arcturus's RoomUserStatusComposer).
inline void write_unit_status(Writer& w, const RoomUnit& u) {
    w.i32(u.id).i32(u.prev_x).i32(u.prev_y).str(height_string(u.prev_z)).i32(u.head_rotation).i32(u.body_rotation);
    if (w.revision() == Revision::Win63) w.i32(0);  // jumpingPower
    std::string status = u.is_user() ? "/flatctrl " + std::to_string(u.rights_level) + "/" : "/";
    if (u.furni_sit) status += "sit " + height_string(*u.furni_sit) + "/";
    else if (u.sitting) status += "sit 0.5/";
    if (u.furni_lay) status += "lay " + height_string(*u.furni_lay) + "/";
    else if (u.laying) status += "lay 0.5/";
    if (u.moving) status += "mv " + std::to_string(u.x) + "," + std::to_string(u.y) + "," + height_string(u.z) + "/";
    if (u.sign) status += "sign " + std::to_string(*u.sign) + "/";
    for (const auto& [key, value] : u.statuses) status += key + " " + value + "/";
    w.str(status);
}
}  // namespace detail

// Users in the room (Arcturus's RoomUsersComposer): those of the given units who are users, or none (the room's bots, of which
// there are none). Pets are hotel/pets' to show.
class RoomUsersComposer : public Composer {
public:
    explicit RoomUsersComposer(std::span<const RoomUnit> units) : Composer(packets::out::ROOM_USERS), units_(units) {}
protected:
    void body(Writer& w) const override {
        const auto shown = [](const RoomUnit& u) { return u.is_user() && !u.invisible; };
        w.i32(int32_t(std::ranges::count_if(units_, shown)));
        for (const RoomUnit& u : units_)
            if (shown(u)) detail::write_room_user(w, u);
    }
private:
    std::span<const RoomUnit> units_;
};

// After a unit's status has been sent: the next one starts from where it is now (Arcturus's RoomUserStatusComposer sets the
// previous location as it composes, wherever it is sent from).
inline void status_sent(RoomUnit& u) {
    u.prev_x = u.x;
    u.prev_y = u.y;
    u.prev_z = u.z;
}

class RoomUserStatusComposer : public Composer {
public:
    explicit RoomUserStatusComposer(std::span<const RoomUnit> units) : Composer(packets::out::ROOM_USER_STATUS), units_(units) {}
    // Those of the units who are users (a newcomer is sent everyone's but the pets', which come after the furniture).
    struct Users {};
    static constexpr Users USERS{};
    RoomUserStatusComposer(std::span<const RoomUnit> units, Users)
        : Composer(packets::out::ROOM_USER_STATUS), units_(units), users_only_(true) {}
    // Only the units at these indices of units: a tick's updated ones.
    RoomUserStatusComposer(std::span<const RoomUnit> units, std::span<const uint16_t> only)
        : Composer(packets::out::ROOM_USER_STATUS), units_(units), only_(only), filtered_(true) {}
protected:
    void body(Writer& w) const override {
        if (users_only_) {
            w.i32(int32_t(std::ranges::count_if(units_, &RoomUnit::is_user)));
            for (const RoomUnit& u : units_)
                if (u.is_user()) detail::write_unit_status(w, u);
            return;
        }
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
    bool users_only_ = false;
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

// Talk, shout or whisper, by the header (Arcturus's RoomChatMessage.serialize): no links in it.
class RoomChatComposer : public Composer {
public:
    RoomChatComposer(uint16_t header, int32_t unit_id, std::string_view message, int32_t emotion, int32_t bubble)
        : Composer(header), id_(unit_id), message_(message), emotion_(emotion), bubble_(bubble) {}
protected:
    void body(Writer& w) const override {
        // No links. Then Nitro v1 reads the line's length; WIN63 its trackingId (the sender's, which turbo-cloud echoes: none here)
        // and, only while bytes remain, a receiver, a bubble width, a hidden name and a location, none of which are sent.
        w.i32(id_).str(message_).i32(emotion_).i32(bubble_).i32(0);
        w.i32(w.revision() == Revision::Win63 ? -1 : int32_t(text::chars(message_)));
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
