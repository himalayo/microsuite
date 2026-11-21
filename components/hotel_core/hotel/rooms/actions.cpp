#include "hotel/rooms/actions.hpp"

#include <algorithm>
#include <cstdlib>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

#include "core/clock.hpp"
#include "hotel/common/text.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

enum class ChatType { Talk, Shout, Whisper };

constexpr int32_t BUBBLE_NORMAL = 0;
constexpr int32_t BUBBLE_AMBASSADOR = 37;  // needs acc_ambassador
constexpr int32_t BUBBLE_LAST = 45;        // Arcturus's RoomChatMessageBubbles: an id past these is the normal one
constexpr std::string_view CHAT_COLORS[] = {"@red@", "@cyan@", "@blue@", "@green@", "@purple@"};  // for club members only
constexpr int32_t ACTION_IDLE = 5;
constexpr int32_t ACTION_LAST = 7;  // Arcturus's RoomUserAction: an unknown action is NONE, 0

int64_t now_s() { return core::now_us() / core::US_PER_S; }

void send_to(User& u, const Composer& p) {
    if (Connection* c = connection_of(u)) send(*c, p);
}

// Arcturus's hasRights: there are no rights lists yet, so the owner.
bool has_rights(const Room& room, const User& u) { return is_room_owner(room, u); }

int32_t mute_left(const User& u) { return int32_t(std::max<int64_t>(0, u.mute_end_s - now_s())); }

// Where the user is, with their unit; both null when not in a room.
struct InRoom {
    Room* room = nullptr;
    RoomUnit* unit = nullptr;
};
InRoom in_room(Connection& c) {
    if (!c.authed || !c.user->room) return {};
    RoomUnit* unit = c.user->room->unit_of(*c.user);
    return unit ? InRoom{c.user->room, unit} : InRoom{};
}

// Arcturus's RoomChatMessage.checkEmotion: the first kind of face found, in this order.
int32_t emotion_of(std::string_view m) {
    const auto has = [m](std::initializer_list<std::string_view> faces) {
        return std::ranges::any_of(faces, [m](std::string_view f) { return m.find(f) != std::string_view::npos; });
    };
    if (has({":)", ":-)", ":]"})) return 1;
    if (has({":@", ">:("})) return 2;
    if (has({":o", ":O", ":0", "O.o", "o.O", "O.O"})) return 3;
    if (has({":(", ":-(", ":["})) return 4;
    return 0;
}

void remove_all(std::string& s, std::string_view what) {
    for (size_t i; (i = s.find(what)) != std::string::npos;) s.erase(i, what.size());
}

// Arcturus's floodMuteHabbo and Habbo.mute: longer each time, and told how long in two packets.
void flood_mute(User& u) {
    u.muted_count++;
    const int32_t seconds = FLOOD_MUTE_S + FLOOD_MUTE_S * u.muted_count * u.muted_count;
    u.chat_counter = 0;
    if (u.rank->no_mute == Access::Yes) return;
    if (mute_left(u) == 0) u.mute_end_s = now_s();
    u.mute_end_s += seconds;
    send_to(u, SecondsComposer{packets::out::FLOOD_COUNTER, mute_left(u)});
    send_to(u, SecondsComposer{packets::out::MUTED_WHISPER, mute_left(u)});
}

// Arcturus's check in Room.talk: past 3 messages, the room's chat protection (0, 1 or 2) decides; the owner is never muted.
bool floods(const Room& room, User& u) {
    if (u.rank->chat_no_flood == Access::Yes) return false;
    const int32_t count = ++u.chat_counter;
    if (count <= 3 || has_rights(room, u)) return false;
    return room.chat_protection == 0 || (room.chat_protection == 1 && count > 4) || (room.chat_protection == 2 && count > 5);
}

// Sends p to u, between the two RoomUserNameChanged of a ranked speaker when there are any.
void send_chat(User& u, const Composer& p, const Composer* prefix, const Composer* clear_prefix) {
    if (prefix) send_to(u, *prefix);
    send_to(u, p);
    if (clear_prefix) send_to(u, *clear_prefix);
}

// Arcturus's Room.talk, for a message as its RoomChatMessage left it.
void talk(Room& room, RoomUnit& unit, std::string message, int32_t emotion, int32_t bubble, ChatType type, User* target) {
    User& u = *unit.user;
    un_idle(room, unit);
    send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_TYPING, unit.id, 0});
    if (message.empty()) return;
    if (floods(room, u)) return flood_mute(u);
    // Trailing whitespace off, as Java's \s+$; nothing left is a single space.
    message.erase(message.find_last_not_of(" \t\n\v\f\r") + 1);
    if (message.empty()) message = " ";

    // A ranked user's name shows the rank's prefix while their message does (room.chat.prefix.format).
    std::optional<RoomUserNameChangedComposer> prefix, clear_prefix;
    if (u.rank->has_prefix()) {
        prefix.emplace(u.id, unit.id,
                       "[<font color=\"" + std::string(u.rank->prefix_color) + "\">" + std::string(u.rank->prefix) + "</font>] " +
                           std::string(u.username()));
        clear_prefix.emplace(u.id, unit.id, std::string(u.username()));
    }
    const Composer* before = prefix ? &*prefix : nullptr;
    const Composer* after = clear_prefix ? &*clear_prefix : nullptr;

    if (type == ChatType::Whisper) {
        const RoomChatComposer whisper{packets::out::ROOM_USER_WHISPER, unit.id, message, emotion, bubble};
        const std::string staff_text = "To " + std::string(target->username()) + ": " + message;
        const RoomChatComposer staff{packets::out::ROOM_USER_WHISPER, unit.id, staff_text, emotion, bubble};
        for (RoomUnit& other : room.units) {
            User& h = *other.user;
            if (&h == target || &h == &u)
                send_chat(h, whisper, before, after);
            else if (h.rank->see_whispers == Access::Yes)
                send_to(h, staff);
        }
        return;
    }
    const bool shout = type == ChatType::Shout;
    const RoomChatComposer chat{shout ? packets::out::ROOM_USER_SHOUT : packets::out::ROOM_USER_TALK, unit.id, message, emotion,
                                bubble};
    const bool no_limit = u.rank->chat_no_limit == Access::Yes;
    const int64_t reach = room.chat_distance;
    for (RoomUnit& other : room.units) {
        const int64_t dx = other.x - unit.x, dy = other.y - unit.y;
        const bool hears = shout || &other == &unit || no_limit || has_rights(room, *other.user) ||
                           (reach >= 0 && dx * dx + dy * dy <= reach * reach);
        if (hears) send_chat(*other.user, chat, before, after);
    }
}

// Talk, Shout and Whisper, as Arcturus's events and RoomChatMessage.
bool on_chat(Connection& c, Reader& r, ChatType type) {
    std::string_view text = r.str();
    // The bubble may be missing: Arcturus then uses the normal one.
    int32_t bubble = r.ok() && r.remaining() >= 4 ? r.i32() : BUBBLE_NORMAL;
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit) return true;
    User& u = *c.user;
    if (mute_left(u) > 0) return true;  // Arcturus's allowTalk: a muted user says nothing at all
    User* target = nullptr;
    if (type == ChatType::Whisper) {  // "name message": no space, no whisper
        const size_t space = text.find(' ');
        if (space == std::string_view::npos) return true;
        const std::string_view name = text.substr(0, space);
        text.remove_prefix(space + 1);
        for (RoomUnit& other : room->units)
            if (text::iequals(other.user->username(), name)) target = other.user;
    }
    if (bubble < 0 || bubble > BUBBLE_LAST || (bubble == BUBBLE_AMBASSADOR && u.rank->ambassador != Access::Yes))
        bubble = BUBBLE_NORMAL;
    std::string message(text);
    const int32_t emotion = emotion_of(message);  // before the colours come out, as Arcturus
    if (!u.inventory.club.active(now_s()))
        for (const std::string_view color : CHAT_COLORS) remove_all(message, color);
    if (text::chars(message) > CHAT_MAX_LENGTH) return true;  // Arcturus reports a scripter, and drops it
    if (type == ChatType::Whisper && !target) return true;
    talk(*room, *unit, std::move(message), emotion, bubble, type, target);
    return true;
}

// Arcturus's Room.dance: told only when it changes.
void set_dance(Room& room, RoomUnit& unit, int32_t dance) {
    if (unit.dance == dance) return;
    unit.dance = dance;
    send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_DANCE, unit.id, dance});
}

// One unit's status, to the room, now.
void send_status(Room& room, RoomUnit& unit) {
    const uint16_t index[] = {uint16_t(&unit - room.units.data())};
    send_room(room, RoomUserStatusComposer{room.units, index});
}

}  // namespace

bool is_idle(const RoomUnit& unit) { return unit.idle_ticks > IDLE_TICKS; }

void un_idle(Room& room, RoomUnit& unit) {
    unit.idle_ticks = 0;
    send_room(room, RoomUnitIdleComposer{unit.id, false});
}

bool tick_idle(Room& room, RoomUnit& unit) {
    if (!is_idle(unit)) {
        unit.idle_ticks++;
        if (is_idle(unit) && unit.dance == 0) send_room(room, RoomUnitIdleComposer{unit.id, true});
        return false;
    }
    unit.idle_ticks++;
    return unit.idle_ticks >= IDLE_KICK_TICKS && !is_room_owner(room, *unit.user);
}

void forget_chat(User& user) {
    if (user.chat_counter > 0) user.chat_counter--;
}

bool on_talk(Connection& c, Reader& r) { return on_chat(c, r, ChatType::Talk); }
bool on_shout(Connection& c, Reader& r) { return on_chat(c, r, ChatType::Shout); }
bool on_whisper(Connection& c, Reader& r) { return on_chat(c, r, ChatType::Whisper); }

bool on_typing(Connection& c, bool typing) {
    const auto [room, unit] = in_room(c);
    if (unit) send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_TYPING, unit->id, typing ? 1 : 0});
    return true;
}

bool on_dance(Connection& c, Reader& r) {
    const int32_t dance = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit || dance < 0 || dance > 5) return true;
    unit->dance = dance;
    un_idle(*room, *unit);
    send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_DANCE, unit->id, dance});
    return true;
}

bool on_action(Connection& c, Reader& r) {
    int32_t action = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit) return true;
    if (action < 0 || action > ACTION_LAST) action = 0;
    if (action == ACTION_IDLE) {  // Arcturus's Room.idle
        unit->idle_ticks = IDLE_TICKS + 1;
        set_dance(*room, *unit, 0);
        send_room(*room, RoomUnitIdleComposer{unit->id, true});
    } else {
        un_idle(*room, *unit);
    }
    send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_ACTION, unit->id, action});
    return true;
}

bool on_sign(Connection& c, Reader& r) {
    const int32_t sign = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit) return true;
    unit->sign = sign;  // shown on the next tick
    un_idle(*room, *unit);
    return true;
}

bool on_sit(Connection& c) {
    const auto [room, unit] = in_room(c);
    if (!unit) return true;
    if (!unit->path.empty() || unit->moving) {  // Arcturus's stopWalking
        unit->path.clear();
        unit->moving = false;
        unit->goal_x = unit->x;
        unit->goal_y = unit->y;
    }
    if (!unit->sitting) {  // Arcturus's makeSit: on a straight rotation
        set_dance(*room, *unit, 0);
        unit->sitting = true;
        unit->body_rotation -= unit->body_rotation % 2;
        send_status(*room, *unit);
    }
    un_idle(*room, *unit);
    return true;
}

bool on_look_at(Connection& c, Reader& r) {
    const int32_t x = r.i32();
    const int32_t y = r.i32();
    if (!r.ok()) return false;
    const auto [room, unit] = in_room(c);
    if (!unit || !room->model_data || !unit->path.empty() || unit->moving || is_idle(*unit)) return true;
    const RoomModel& m = *room->model_data;
    if ((x == unit->x && y == unit->y) || x < 0 || y < 0 || x >= m.width() || y >= m.height()) return true;
    // Arcturus's lookAtPoint: the body turns too when standing; the head only as far as one step from the body.
    const int32_t rotation = rotation_towards(unit->x, unit->y, x, y);
    if (!unit->sitting) unit->body_rotation = rotation;
    if (std::abs(rotation - unit->body_rotation) <= 1) unit->head_rotation = rotation;
    unit->status_changed = true;  // sent on the next tick
    return true;
}

}  // namespace hotel
