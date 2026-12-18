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
#include "platform/platform.hpp"

namespace hotel {

namespace {

enum class ChatType { Talk, Shout, Whisper };

constexpr int32_t BUBBLE_NORMAL = 0;
constexpr int32_t BUBBLE_ALERT = 1;       // Arcturus's RoomChatMessageBubbles.ALERT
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

// Arcturus's check in Room.talk: past 3 messages, the room's chat protection (0, 1 or 2) decides; the owner is never muted. Looked at
// only: count_chat counts the message once it is said.
bool would_flood(const Room& room, const User& u) {
    if (u.rank().chat_no_flood == Access::Yes) return false;
    const int32_t count = u.room_state.chat_counter + 1;
    if (count <= 3 || has_rights(room, u)) return false;
    return room.chat_protection == 0 || (room.chat_protection == 1 && count > 4) || (room.chat_protection == 2 && count > 5);
}

void count_chat(User& u) {
    if (u.rank().chat_no_flood != Access::Yes) u.room_state.chat_counter++;
}

// Sends p to u, between the two RoomUserNameChanged of a ranked speaker when there are any. Shared: a line is composed once for
// everyone who hears it.
void send_chat(User& u, SharedPacket& p, SharedPacket* prefix, SharedPacket* clear_prefix) {
    Connection* c = connection_of(u);
    if (!c) return;
    if (prefix) prefix->send(*c);
    p.send(*c);
    if (clear_prefix) clear_prefix->send(*c);
}

// A ranked user's name shows the rank's prefix while their message does (room.chat.prefix.format): the two name changes around it.
struct Prefix {
    std::optional<RoomUserNameChangedComposer> before, after;
    std::optional<SharedPacket> shared_before, shared_after;  // theirs, for everyone who hears the line

    explicit Prefix(const User& u, const RoomUnit& unit) {
        if (!u.rank().has_prefix()) return;
        before.emplace(u.id, unit.id,
                       "[<font color=\"" + std::string(u.rank().prefix_color) + "\">" + std::string(u.rank().prefix) + "</font>] " +
                           std::string(u.username()));
        after.emplace(u.id, unit.id, std::string(u.username()));
        shared_before.emplace(*before);
        shared_after.emplace(*after);
    }
    SharedPacket* first() { return shared_before ? &*shared_before : nullptr; }
    SharedPacket* last() { return shared_after ? &*shared_after : nullptr; }
};

// The rest of Arcturus's Room.talk for a line heard: everyone it reaches hears it.
void say(Room& room, RoomUnit& unit, const std::string& message, int32_t emotion, int32_t bubble, bool shout) {
    User& u = *unit.user;
    Prefix prefix{u, unit};
    const RoomChatComposer chat{shout ? packets::out::ROOM_USER_SHOUT : packets::out::ROOM_USER_TALK, unit.id, message, emotion,
                                bubble};
    SharedPacket line{chat};
    const bool no_limit = u.rank().chat_no_limit == Access::Yes;
    const int64_t reach = room.chat_distance;
    for (RoomUnit& other : room.users()) {
        const int64_t dx = other.x - unit.x, dy = other.y - unit.y;
        const bool hears = shout || &other == &unit || no_limit || has_rights(room, *other.user) ||
                           (reach >= 0 && dx * dx + dy * dy <= reach * reach);
        User& h = *other.user;
        if (!hears || h.ignores(u)) continue;
        // As Arcturus: no name prefix for old chat, in talk and shouts only.
        send_chat(h, line, h.settings.old_chat ? nullptr : prefix.first(), h.settings.old_chat ? nullptr : prefix.last());
    }
}

// Trailing whitespace off, as Java's \s+$; nothing left is a single space.
void trim(std::string& message) {
    message.erase(message.find_last_not_of(" \t\n\v\f\r") + 1);
    if (message.empty()) message = " ";
}

// Arcturus's Room.talk for a whisper, said at once: no command, client or wired hears one, but it counts towards a flood.
void whisper(Room& room, RoomUnit& unit, std::string message, int32_t emotion, int32_t bubble, User& target) {
    User& u = *unit.user;
    filter_room_chat(room, u, message);
    if (muted_in_room(room, u, now_s())) return;  // as Arcturus: after the user stops idling and typing
    trim(message);
    if (would_flood(room, u)) return flood_mute(u);
    count_chat(u);
    Prefix prefix{u, unit};
    const RoomChatComposer whisper{packets::out::ROOM_USER_WHISPER, unit.id, message, emotion, bubble};
    const std::string staff_text = "To " + std::string(target.username()) + ": " + message;
    const RoomChatComposer staff{packets::out::ROOM_USER_WHISPER, unit.id, staff_text, emotion, bubble};
    SharedPacket to_them{whisper}, to_staff{staff};
    for (RoomUnit& other : room.users()) {
        User& h = *other.user;
        if (&h == &target || &h == &u) {
            if (!h.ignores(u)) send_chat(h, to_them, prefix.first(), prefix.last());
        } else if (h.rank().see_whispers == Access::Yes) {
            if (Connection* c = connection_of(h)) to_staff.send(*c);
        }
    }
}

// ---- rooms.Chat's own steps ----

core::Reply on_filtering(Hotel& h, RoomChatLine& line, core::Ticket) {
    const Speaker s = speaker_of(h, line);
    if (s.unit) {
        filter_room_chat(*s.room, *s.user, line.message);
        trim(line.message);
    }
    return core::Reply::now();
}

core::Reply on_checking(Hotel& h, RoomChatLine& line, core::Ticket) {
    const Speaker s = speaker_of(h, line);
    if (s.unit && muted_in_room(*s.room, *s.user, now_s())) return core::Reply::now({core::Verdict::Cancel, ChatSequence::MUTED});
    return core::Reply::now();
}

core::Reply on_flooding(Hotel& h, RoomChatLine& line, core::Ticket) {
    const Speaker s = speaker_of(h, line);
    if (s.unit && would_flood(*s.room, *s.user)) return core::Reply::now({core::Verdict::Cancel, ChatSequence::FLOOD});
    return core::Reply::now();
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
    // What speaking does whatever comes of the line (Arcturus's Room.talk, first).
    un_idle(*room, *unit);
    send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_TYPING, unit->id, 0});
    if (!message.empty() && type != ChatType::Whisper) {
        h.rooms.chat.start(RoomChatLine{.room_id = room->id,
                                   .user_id = u.id,
                                   .said = std::string(text),
                                   .message = std::move(message),
                                   .emotion = emotion,
                                   .bubble = bubble,
                                   .shout = type == ChatType::Shout,
                                   .reply = {}});
        return true;  // logged once done (ChatSequence::after)
    }
    if (!message.empty()) whisper(*room, *unit, std::move(message), emotion, bubble, *target);
    // As Arcturus logs it: the text as the user wrote it, heard or not.
    h.rooms.async_events.publish(ChatSaid{.at_s = now_s(),
                                          .room_id = room->id,
                                          .user_id = u.id,
                                          .to = target ? target->id : 0,
                                          .message = std::string(text),
                                          .outcome = {}});
    return true;
}

}  // namespace

// ---- rooms.Chat (hotel/rooms/sequences.hpp) ----

Speaker speaker_of(Hotel& h, const RoomChatLine& line) {
    User* u = h.users.find_by_id(line.user_id);
    Room* room = u ? u->room : nullptr;
    RoomUnit* unit = room && room->id == line.room_id ? room->unit_of(*u) : nullptr;
    return unit ? Speaker{room, unit, u} : Speaker{};
}

bool ChatSequence::recheck(Hotel& h, const RoomChatLine& l) { return speaker_of(h, l).unit != nullptr; }

void ChatSequence::commit(Hotel& h, RoomChatLine& l, const core::Outcome& outcome) {
    using Kind = core::Outcome::Kind;
    const Speaker s = speaker_of(h, l);
    if (outcome.kind == Kind::Aborted || !s.unit) return;
    User& u = *s.user;
    // Got as far as the room's wired: its triggers that hear the line light up, and go off (Arcturus's wired heard it before the
    // flood count, and before anyone else).
    if (outcome.step >= uint8_t(Step::Hearing)) h.rooms.events.publish(h, UnitHeard{*s.room, *s.unit, l.message});
    switch (outcome.kind) {
        case Kind::Committed:
            count_chat(u);
            say(*s.room, *s.unit, l.message, l.emotion, l.bubble, l.shout);
            break;
        case Kind::Claimed:
            if (outcome.reason == WIRED) {  // the user alone sees what they said
                if (u.online()) send_to(u, RoomChatComposer{packets::out::ROOM_USER_WHISPER, s.unit->id, l.message, l.emotion, l.bubble});
            } else if (!l.reply.empty()) {  // a command's reply, whispered as Arcturus's handlers whisper
                send_to(u, RoomChatComposer{packets::out::ROOM_USER_WHISPER, s.unit->id, l.reply, 0, BUBBLE_ALERT});
            }
            break;
        case Kind::Cancelled:
            if (outcome.reason == FLOOD) flood_mute(u);
            break;
        case Kind::Aborted:
            break;
    }
}

void ChatSequence::after(Hotel& h, RoomChatLine& l, const core::Outcome& outcome) {
    // As Arcturus logs it: the text as the user wrote it, heard or not.
    h.rooms.async_events.publish(
        ChatSaid{.at_s = now_s(), .room_id = l.room_id, .user_id = l.user_id, .to = 0, .message = std::move(l.said), .outcome = outcome});
}

void listen_chat(Hotel& h) {
    h.rooms.chat.join(ChatSequence::Step::Filtering, on_filtering);
    h.rooms.chat.join(ChatSequence::Step::Checking, on_checking);
    h.rooms.chat.join(ChatSequence::Step::Flooding, on_flooding);
    // The bus is drained on the game thread as soon as it has something: at the end of the packet that published, or in a turn
    // posted for it (an API client's answer, a tick); by housekeeping when that cannot be posted, which also gives a participant
    // that does not answer in time its default.
    h.rooms.async_events.wake_with([&h] {
        if (h.in_message) return;  // on_message drains it
        if (!platform::post([&h] { h.rooms.async_events.drain(h); }))
            LOGW("rooms", "game thread queue full: the rooms' asynchronous events wait for housekeeping");
    });
    h.events.listen<Housekeeping>([](Hotel& h, const Housekeeping&) {
        h.rooms.chat.expire(core::now_us());
        h.rooms.async_events.drain(h);
    });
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
