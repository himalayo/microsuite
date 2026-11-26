#include "hotel/rooms/rights.hpp"

#include <algorithm>
#include <string>

#include "hotel/inventory/composers.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/users/users.hpp"
#include "core/clock.hpp"

namespace hotel {

namespace {

int64_t now_s() { return core::now_us() / core::US_PER_S; }

constexpr int32_t BUBBLE_ALERT = 1;  // Arcturus's RoomChatMessageBubbles.ALERT

// Arcturus's RoomBanTypes, by the name the client sends.
constexpr struct {
    std::string_view name;
    int64_t seconds;
} BAN_TYPES[] = {
    {"RWUAM_BAN_USER_HOUR", 60 * 60},
    {"RWUAM_BAN_USER_DAY", 24 * 60 * 60},
    {"RWUAM_BAN_USER_PERM", 10LL * 365 * 24 * 60 * 60},
};

// The user in the room with this id (Arcturus's room.getHabbo(id)), or nullptr.
User* user_in_room(Room& room, int32_t user_id) {
    for (RoomUnit& unit : room.units)
        if (unit.user->id == user_id) return unit.user;
    return nullptr;
}

bool contains(const std::vector<int32_t>& v, int32_t id) { return std::ranges::find(v, id) != v.end(); }

// Arcturus's Room.giveRights(userId).
void give_rights(Hotel& h, Room& room, int32_t user_id) {
    if (contains(room.rights, user_id)) return;
    room.rights.push_back(user_id);
    h.rooms.changed(room);
    if (User* target = user_in_room(room, user_id)) {
        send_rights(h, *target, room);
        send_room(room, RoomRightsAddedComposer{room.id, user_id, target->username()});
        return;
    }
    // Not in the room: told by the name the owner's friend list has for them, when the owner is online.
    const User* owner = h.users.find_by_id(room.owner_id);
    const User* friend_user = h.users.find_by_id(user_id);
    if (owner && owner->online() && friend_user && h.friends.are_friends(owner->id, user_id))
        send_room(room, RoomRightsAddedComposer{room.id, user_id, friend_user->username()});
}

// Arcturus's Room.ejectUserFurni: the user's furniture in the room back to their inventory, which tells them when online (with none,
// an empty AddHabboItem). There is no furniture in rooms yet.
void eject_user_furni(Hotel& h, int32_t user_id) {
    if (User* u = h.users.find_by_id(user_id); u && u->online())
        send_to(*u, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, std::span<const int32_t>{}});
}

// Arcturus's Room.removeRights(userId): the room is told whether or not they had any.
void remove_rights(Hotel& h, Room& room, int32_t user_id) {
    send_room(room, RoomUserIdComposer{packets::out::ROOM_RIGHTS_LIST_REMOVE, room.id, user_id});
    if (std::erase(room.rights, user_id) > 0) h.rooms.changed(room);
    if (User* target = user_in_room(room, user_id)) {
        eject_user_furni(h, user_id);
        if (RoomUnit* unit = room.unit_of(*target)) unit->rights_level = RIGHTS_NONE;
        send_rights(h, *target, room);
    }
}

// Arcturus's Room.unbanHabbo: the room is told even when there was no ban.
void unban(Hotel& h, Room& room, int32_t user_id) {
    if (std::erase_if(room.bans, [&](const Room::Ban& b) { return b.user_id == user_id; }) > 0) h.rooms.changed(room);
    send_room(room, RoomUserIdComposer{packets::out::ROOM_UNBANNED, room.id, user_id});
}

// Arcturus's Room.kickHabbo(habbo, true): told, then walked to the door, which takes them out; at once when there is no way there
// or they stand next to it.
void kick(Hotel& h, Room& room, User& target) {
    send_to(target, GenericErrorComposer{GenericErrorComposer::KICKED});
    RoomUnit* unit = room.unit_of(target);
    if (!unit || !room.model_data) return;
    const RoomModel& m = *room.model_data;
    unit->path = find_path(room, *unit, m.door_x(), m.door_y());
    unit->goal_x = m.door_x();
    unit->goal_y = m.door_y();
    if (unit->path.size() <= 1) {
        unit->path.clear();
        leave_room(h, target, true);
    }
}

}  // namespace

int32_t send_rights(Hotel& h, User& u, Room& room) {
    int32_t level = RIGHTS_NONE;
    if (is_room_owner(room, u)) {
        send_to(u, Composer{packets::out::ROOM_OWNER});
        level = RIGHTS_MODERATOR;
    } else if (has_rights(room, u)) {
        level = RIGHTS_RIGHTS;
    }
    send_to(u, RoomRightsComposer{level});
    if (RoomUnit* unit = room.unit_of(u)) {
        unit->rights_level = level;
        unit->status_changed = true;
    }
    if (level == RIGHTS_MODERATOR) send_to(u, RoomRightsListComposer{room, h.users});
    return level;
}

bool is_banned(Room& room, const User& u, int64_t now_s) {
    const auto it = std::ranges::find(room.bans, u.id, &Room::Ban::user_id);
    if (it == room.bans.end()) return false;
    if (it->end_s > now_s && u.rank().any_room_owner != Access::Yes && u.rank().enter_any_room != Access::Yes) return true;
    // Arcturus's unbanHabbo, which also runs for a ban that holds but not for this user.
    room.bans.erase(it);
    send_room(room, RoomUserIdComposer{packets::out::ROOM_UNBANNED, room.id, u.id});
    return false;
}

bool muted_in_room(Room& room, User& u, int64_t now_s) {
    if (u.rank().no_mute == Access::Yes) return false;
    if (room.muted && !has_rights(room, u)) return true;
    if (is_room_owner(room, u) || has_rights(room, u)) return false;  // Arcturus's isMuted(habbo)
    const auto it = std::ranges::find(room.mutes, u.id, &Room::Mute::user_id);
    if (it == room.mutes.end()) return false;
    if (it->end_s <= now_s) {
        room.mutes.erase(it);
        return false;
    }
    send_to(u, SecondsComposer{packets::out::USER_MUTED, int32_t(it->end_s - now_s)});
    return true;
}

bool on_give_rights(Hotel& h, Connection& c, Reader& r) {
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    if (!c.user->room) return true;
    Room& room = *c.user->room;
    if (!is_room_owner(room, *c.user)) return true;
    // Someone in the room, or a friend of the one giving them.
    if (user_in_room(room, user_id) || h.friends.are_friends(c.user->id, user_id)) give_rights(h, room, user_id);
    return true;
}

bool on_take_rights(Hotel& h, Connection& c, Reader& r) {
    const int32_t n = r.i32();
    if (!r.ok()) return false;
    if (!c.user->room) return true;
    Room& room = *c.user->room;
    if (!is_room_owner(room, *c.user)) return true;
    for (int32_t i = 0; i < n; i++) {
        const int32_t user_id = r.i32();
        if (!r.ok()) return false;
        remove_rights(h, room, user_id);
    }
    return true;
}

bool on_take_own_rights(Hotel& h, Connection& c, Reader& r) {
    const int32_t room_id = r.i32();
    if (!r.ok()) return false;
    if (Room* room = h.rooms.find_active(room_id)) remove_rights(h, *room, c.user->id);
    return true;
}

bool on_take_all_rights(Hotel& h, Connection& c, Reader& r) {
    const int32_t room_id = r.i32();
    if (!r.ok()) return false;
    if (!c.user->room || c.user->room->id != room_id) return true;
    Room& room = *c.user->room;
    if (!is_room_owner(room, *c.user)) return true;
    // As Arcturus: those in the room are told, but their units keep their level, so the refresh after gives them rights again
    // until they leave (its hasRights counts a unit's level).
    for (const int32_t id : std::vector<int32_t>(room.rights))
        if (User* target = user_in_room(room, id)) {
            // Arcturus's RoomUserRemoveRightsComposer is [room][user], but Nitro reads the header as NoSuchFlat, [room] alone:
            // the user would be bytes it never reads.
            send_room(room, RoomIdComposer{packets::out::ROOM_USER_REMOVE_RIGHTS, room.id});
            send_to(*target, RoomRightsComposer{RIGHTS_NONE});
        }
    for (const int32_t id : room.rights) eject_user_furni(h, id);
    room.rights.clear();
    h.rooms.changed(room);
    for (RoomUnit& unit : room.units) send_rights(h, *unit.user, room);
    return true;
}

bool on_rights_list(Hotel& h, Connection& c, Reader&) {
    if (!c.user->room) return true;
    if (is_room_owner(*c.user->room, *c.user)) send(c, RoomRightsListComposer{*c.user->room, h.users});
    return true;
}

bool on_kick(Hotel& h, Connection& c, Reader& r) {
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    if (!c.user->room) return true;
    User& u = *c.user;
    Room& room = *u.room;
    User* target = user_in_room(room, user_id);
    if (!target) return true;
    if (target->rank().unkickable == Access::Yes) {
        if (const RoomUnit* unit = room.unit_of(u)) {
            std::string text = "%username% is unkickable!";  // the base data's commands.error.cmd_kick.unkickable
            text.replace(text.find("%username%"), 10, target->username());
            send(c, RoomChatComposer{packets::out::ROOM_USER_WHISPER, unit->id, text, 0, BUBBLE_ALERT});
        }
        return true;
    }
    if (is_room_owner(room, *target)) return true;
    if (has_rights(room, u) || u.rank().any_room_owner == Access::Yes || u.rank().ambassador == Access::Yes) {
        kick(h, room, *target);
        h.events.publish(h, UserKicked{room, u, *target});
    }
    return true;
}

bool on_ban(Hotel& h, Connection& c, Reader& r) {
    const int32_t user_id = r.i32();
    const int32_t room_id = r.i32();
    const std::string_view type = r.str();
    if (!r.ok()) return false;
    const auto t = std::ranges::find(BAN_TYPES, type, [](const auto& b) { return b.name; });
    if (t == std::end(BAN_TYPES)) return true;  // Arcturus's valueOf throws
    Room* room = h.rooms.find_active(room_id);
    if (!room || !has_rights(*room, *c.user)) return true;
    User* target = h.users.find_by_id(user_id);
    if (!target || target->rank().unkickable == Access::Yes) return true;
    std::erase_if(room->bans, [&](const Room::Ban& b) { return b.user_id == user_id; });
    room->bans.push_back({user_id, std::string(target->username()), now_s() + t->seconds});
    h.rooms.changed(*room);
    if (target->online() && target->room == room) {
        const int32_t unit_id = room->unit_of(*target)->id;
        leave_room(h, *target, false, false);  // Arcturus's removeHabbo, which leaves the room as the user's current one
        target->room_state.removed_from = {room->id, unit_id};
        send_to(*target, RoomEnterErrorComposer{RoomEnterErrorComposer::BANNED});
    }
    return true;
}

bool on_unban(Hotel& h, Connection& c, Reader& r) {
    const int32_t user_id = r.i32();
    const int32_t room_id = r.i32();
    if (!r.ok()) return false;
    Room* room = h.rooms.find_active(room_id);
    if (room && is_room_owner(*room, *c.user)) unban(h, *room, user_id);
    return true;
}

bool on_ban_list(Hotel& h, Connection& c, Reader& r) {
    const int32_t room_id = r.i32();
    if (!r.ok()) return false;
    const Room* room = h.rooms.find_active(room_id);
    const int64_t now = now_s();
    if (room && std::ranges::any_of(room->bans, [&](const Room::Ban& b) { return b.end_s > now; }))
        send(c, RoomBanListComposer{*room, now});
    // Arcturus counts the room settings' moderation tab as seen, whatever room was asked for.
    h.events.publish(h, RoomModerationSeen{*c.user});
    return true;
}

bool on_mute_user(Hotel& h, Connection& c, Reader& r) {
    const int32_t user_id = r.i32();
    const int32_t room_id = r.i32();
    const int32_t minutes = r.i32();
    if (!r.ok()) return false;
    Room* room = h.rooms.find_active(room_id);
    if (!room) return true;
    const Rank& rank = c.user->rank();
    if (!has_rights(*room, *c.user) && rank.mute_anyone != Access::Yes && rank.ambassador != Access::Yes) return true;
    User* target = user_in_room(*room, user_id);
    if (!target) return true;
    const int64_t end = now_s() + int64_t(minutes) * 60;
    if (const auto it = std::ranges::find(room->mutes, user_id, &Room::Mute::user_id); it != room->mutes.end()) it->end_s = end;
    else room->mutes.push_back({user_id, end});
    send_to(*target, SecondsComposer{packets::out::USER_MUTED, int32_t(int64_t(minutes) * 60)});
    h.events.publish(h, UserMuted{*room, *c.user, *target, minutes});
    return true;
}

bool on_room_mute(Hotel&, Connection& c, Reader&) {
    if (!c.user->room) return true;
    Room& room = *c.user->room;
    if (!is_room_owner(room, *c.user)) return true;
    room.muted = !room.muted;
    send(c, RoomMutedComposer{room.muted});
    return true;
}

bool on_doorbell(Hotel& h, Connection& c, Reader& r) {
    if (!c.user->room || !has_rights(*c.user->room, *c.user)) return true;
    const std::string_view name = r.str();
    const bool let_in = r.boolean();
    if (!r.ok()) return false;
    Room& room = *c.user->room;
    User* target = h.users.find_by_username(name);
    if (!target || !target->online() || target->room_state.room_queue != room.id) return true;
    send_room(room, HideDoorbellComposer{target->username()});  // Arcturus's removeFromQueue
    if (let_in) {
        send_to(*target, HideDoorbellComposer{});
        enter_room_past_checks(h, *target, room);
    } else {
        send_to(*target, RoomAccessDeniedComposer{});
        send_to(*target, Composer{packets::out::HOTEL_VIEW});
    }
    target->room_state.room_queue = 0;
    return true;
}

}  // namespace hotel
