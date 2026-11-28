#include "hotel/commands/commands.hpp"

#include <array>
#include <utility>

#include "hotel/common/settings.hpp"
#include "hotel/common/text.hpp"
#include "hotel/groups/membership.hpp"
#include "hotel/hotel.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/rights.hpp"

namespace hotel::commands {

namespace {

constexpr size_t MAX_WORDS = 32;  // words past these are not looked at; no command takes as many

// Java's String.split(" "): at each space, trailing empty parts dropped; an empty string is one empty part.
size_t split(std::string_view line, std::array<std::string_view, MAX_WORDS>& out) {
    size_t n = 0;
    for (size_t at = 0; n < out.size();) {
        const size_t space = line.find(' ', at);
        out[n++] = line.substr(at, space == std::string_view::npos ? std::string_view::npos : space - at);
        if (space == std::string_view::npos) break;
        at = space + 1;
    }
    size_t kept = n;
    while (kept > 1 && out[kept - 1].empty()) kept--;
    if (kept == 1 && out[0].empty() && n > 1) kept = 0;  // Java: " ".split(" ") is empty; "".split(" ") is [""]
    return kept;
}

}  // namespace

const Command* Table::find(std::string_view key) const {
    for (const Command* c : commands_)
        for (std::string_view k : c->keys)
            if (text::iequals(k, key)) return c;
    return nullptr;
}

void add_command(Hotel& h, const Command& command) { h.commands.add(command); }

// Arcturus's handleCommand: hasPermission(permission, the room's rights || acc_placefurni || the room's group's rights).
bool allowed(const Command& command, const Room& room, const User& user) {
    const size_t rank = size_t(user.rank().id) - 1;
    const char access = rank < command.ranks.size() ? command.ranks[rank] : '0';
    if (access == '1') return true;
    if (access != '2') return false;
    return has_rights(room, user) || user.rank().place_furni == Access::Yes ||
           (room.group && group_rights_level(*room.group, user.id) >= RIGHTS_GROUP_RIGHTS);
}

bool run(Hotel& h, Room& room, RoomUnit& unit, std::string_view line) {
    if (!line.starts_with(':') || !unit.user) return false;
    std::array<std::string_view, MAX_WORDS> words;
    const size_t n = split(line.substr(1), words);
    if (n == 0) return false;
    const Command* command = h.commands.find(words[0]);
    User& user = *unit.user;
    if (!command || !allowed(*command, room, user)) return false;
    send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_TYPING, unit.id, 0});
    Call call{h, user, room, unit, std::span<const std::string_view>(words.data(), n)};
    return command->handle(call);
}

void whisper(User& user, std::string_view message, int32_t bubble) {
    const RoomUnit* unit = user.room ? user.room->unit_of(user) : nullptr;
    if (unit) send_to(user, RoomChatComposer{packets::out::ROOM_USER_WHISPER, unit->id, message, 0, bubble});
}

void whisper(User& user, std::string_view message) { whisper(user, message, user.settings.chat_color); }

void with_text(Hotel& h, User& user, std::string key, std::function<void(Hotel&, User&, std::string_view)> done) {
    with_texts(h, user, {key}, [key, done = std::move(done)](Hotel& h, User& u, const Settings& texts) { done(h, u, texts.str(key, "")); });
}

std::string replace(std::string text, std::string_view what, std::string_view with) {
    if (what.empty()) return text;
    for (size_t at = 0; (at = text.find(what, at)) != std::string::npos; at += with.size()) text.replace(at, what.size(), with);
    return text;
}

}  // namespace hotel::commands
