#include "hotel/rooms/chat.hpp"

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

#include "core/clock.hpp"
#include "hotel/rooms/api.hpp"
#include "hotel/common/text.hpp"
#include "hotel/rooms/settings.hpp"
#include "hotel/hotel.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/rights.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

enum class ChatType { Talk, Shout, Whisper };

constexpr int32_t BUBBLE_NORMAL = 0;
constexpr int32_t BUBBLE_AMBASSADOR = 37;  // needs acc_ambassador
constexpr int32_t BUBBLE_LAST = 45;        // Arcturus's RoomChatMessageBubbles: an id past these is the normal one
constexpr std::string_view CHAT_COLORS[] = {"@red@", "@cyan@", "@blue@", "@green@", "@purple@"};  // for club members only

int64_t now_s() { return core::now_us() / core::US_PER_S; }


// Arcturus's RoomChatMessage.checkEmotion: the first kind of face found, in this order.
int32_t emotion_of(std::string_view m);

}  // namespace

int32_t chat_emotion(std::string_view message) { return emotion_of(message); }

namespace {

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

// Arcturus's floodMuteHabbo: longer each time.
void flood_mute(User& u) {
    u.room_state.muted_count++;
    const int32_t seconds = FLOOD_MUTE_S + FLOOD_MUTE_S * u.room_state.muted_count * u.room_state.muted_count;
    u.room_state.chat_counter = 0;
    mute_user(u, seconds);
}

// Arcturus's check in Room.talk: past 3 messages, the room's chat protection (0, 1 or 2) decides; the owner is never muted.
bool floods(const Room& room, User& u) {
    if (u.rank().chat_no_flood == Access::Yes) return false;
    const int32_t count = ++u.room_state.chat_counter;
    if (count <= 3 || has_rights(room, u)) return false;
    return room.chat_protection == 0 || (room.chat_protection == 1 && count > 4) || (room.chat_protection == 2 && count > 5);
}

// Sends p to u, between the two RoomUserNameChanged of a ranked speaker when there are any.
void send_chat(User& u, const Composer& p, const Composer* prefix, const Composer* clear_prefix) {
    if (prefix) send_to(u, *prefix);
    send_to(u, p);
    if (clear_prefix) send_to(u, *clear_prefix);
}

void speak(Hotel& h, Room& room, RoomUnit& unit, std::string message, int32_t emotion, int32_t bubble, ChatType type, User* target);

// Arcturus's Room.talk, for a message as its RoomChatMessage left it.
// said: the line as the packet had it, which is what a command is read from (Arcturus's getUnfilteredMessage).
void talk(Hotel& h, Room& room, RoomUnit& unit, std::string message, std::string_view said, int32_t emotion, int32_t bubble, ChatType type,
          User* target) {
    User& u = *unit.user;
    un_idle(room, unit);
    send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_TYPING, unit.id, 0});
    if (message.empty()) return;
    filter_room_chat(room, u, message);
    if (muted_in_room(room, u, now_s())) return;  // as Arcturus: after the user stops idling and typing
    // Trailing whitespace off, as Java's \s+$; nothing left is a single space.
    message.erase(message.find_last_not_of(" \t\n\v\f\r") + 1);
    if (message.empty()) message = " ";
    // Said aloud, a client of the API may take it first (the chat commands: Arcturus's CommandHandler), or give it back to be said.
    if (type != ChatType::Whisper && rooms_api::intercept(h, room, unit, said, message, emotion, bubble, type == ChatType::Shout)) return;
    speak(h, room, unit, std::move(message), emotion, bubble, type, target);
}

// The rest of Room.talk: what no client took is heard.
void speak(Hotel& h, Room& room, RoomUnit& unit, std::string message, int32_t emotion, int32_t bubble, ChatType type, User* target) {
    User& u = *unit.user;
    // Said aloud, a wired trigger may hear it first (before the flood count, as Arcturus): the room then hears nothing, and the user
    // alone sees what they said.
    if (type != ChatType::Whisper) {
        bool taken = false;
        h.rooms.events.publish(h, UnitSaying{room, unit, message, taken});
        if (taken) {
            if (u.online()) send_to(u, RoomChatComposer{packets::out::ROOM_USER_WHISPER, unit.id, message, emotion, bubble});
            return;
        }
    }
    if (floods(room, u)) return flood_mute(u);

    // A ranked user's name shows the rank's prefix while their message does (room.chat.prefix.format).
    std::optional<RoomUserNameChangedComposer> prefix, clear_prefix;
    if (u.rank().has_prefix()) {
        prefix.emplace(u.id, unit.id,
                       "[<font color=\"" + std::string(u.rank().prefix_color) + "\">" + std::string(u.rank().prefix) + "</font>] " +
                           std::string(u.username()));
        clear_prefix.emplace(u.id, unit.id, std::string(u.username()));
    }
    const Composer* before = prefix ? &*prefix : nullptr;
    const Composer* after = clear_prefix ? &*clear_prefix : nullptr;

    if (type == ChatType::Whisper) {
        const RoomChatComposer whisper{packets::out::ROOM_USER_WHISPER, unit.id, message, emotion, bubble};
        const std::string staff_text = "To " + std::string(target->username()) + ": " + message;
        const RoomChatComposer staff{packets::out::ROOM_USER_WHISPER, unit.id, staff_text, emotion, bubble};
        for (RoomUnit& other : room.users()) {
            User& h = *other.user;
            if (&h == target || &h == &u) {
                if (!h.ignores(u)) send_chat(h, whisper, before, after);
            } else if (h.rank().see_whispers == Access::Yes) {
                send_to(h, staff);
            }
        }
        return;
    }
    const bool shout = type == ChatType::Shout;
    const RoomChatComposer chat{shout ? packets::out::ROOM_USER_SHOUT : packets::out::ROOM_USER_TALK, unit.id, message, emotion,
                                bubble};
    const bool no_limit = u.rank().chat_no_limit == Access::Yes;
    const int64_t reach = room.chat_distance;
    for (RoomUnit& other : room.users()) {
        const int64_t dx = other.x - unit.x, dy = other.y - unit.y;
        const bool hears = shout || &other == &unit || no_limit || has_rights(room, *other.user) ||
                           (reach >= 0 && dx * dx + dy * dy <= reach * reach);
        User& h = *other.user;
        if (!hears || h.ignores(u)) continue;
        // As Arcturus: no name prefix for old chat, in talk and shouts only.
        send_chat(h, chat, h.settings.old_chat ? nullptr : before, h.settings.old_chat ? nullptr : after);
    }
}

// Talk, Shout and Whisper, as Arcturus's events and RoomChatMessage.
bool on_chat(Hotel& h, Connection& c, Reader& r, ChatType type) {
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
        for (RoomUnit& other : room->users())
            if (text::iequals(other.user->username(), name)) target = other.user;
    }
    if (bubble < 0 || bubble > BUBBLE_LAST || (bubble == BUBBLE_AMBASSADOR && u.rank().ambassador != Access::Yes))
        bubble = BUBBLE_NORMAL;
    std::string message(text);
    const int32_t emotion = emotion_of(message);  // before the colours come out, as Arcturus
    if (!u.inventory.club.active(now_s()))
        for (const std::string_view color : CHAT_COLORS) remove_all(message, color);
    if (text::chars(message) > CHAT_MAX_LENGTH) return true;  // Arcturus reports a scripter, and drops it
    if (type == ChatType::Whisper && !target) return true;
    talk(h, *room, *unit, std::move(message), text, emotion, bubble, type, target);
    // As Arcturus logs it: the text as the user wrote it, heard or not.
    h.rooms.events.publish(h, UserChatted{*room, u, text, target ? target->id : 0});
    return true;
}

}  // namespace

void say_aloud(Hotel& h, Room& room, RoomUnit& unit, std::string message, int32_t emotion, int32_t bubble, bool shout) {
    speak(h, room, unit, std::move(message), emotion, bubble, shout ? ChatType::Shout : ChatType::Talk, nullptr);
}

int32_t mute_left(const User& u) { return int32_t(std::max<int64_t>(0, u.room_state.mute_end_s - now_s())); }

void mute_user(User& u, int32_t seconds) {
    if (seconds <= 0 || u.rank().no_mute == Access::Yes) return;
    if (mute_left(u) == 0) u.room_state.mute_end_s = now_s();
    u.room_state.mute_end_s += seconds;
    send_to(u, SecondsComposer{packets::out::FLOOD_COUNTER, mute_left(u)});
    send_to(u, SecondsComposer{packets::out::MUTED_WHISPER, mute_left(u)});
}

void forget_chat(User& user) {
    if (user.room_state.chat_counter > 0) user.room_state.chat_counter--;
}

bool on_talk(Hotel& h, Connection& c, Reader& r) { return on_chat(h, c, r, ChatType::Talk); }
bool on_shout(Hotel& h, Connection& c, Reader& r) { return on_chat(h, c, r, ChatType::Shout); }
bool on_whisper(Hotel& h, Connection& c, Reader& r) { return on_chat(h, c, r, ChatType::Whisper); }

namespace {
bool show_typing(Connection& c, bool typing) {
    const auto [room, unit] = in_room(c);
    if (unit) send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_TYPING, unit->id, typing ? 1 : 0});
    return true;
}
}  // namespace

bool on_start_typing(Hotel&, Connection& c, Reader&) { return show_typing(c, true); }
bool on_stop_typing(Hotel&, Connection& c, Reader&) { return show_typing(c, false); }

}  // namespace hotel
