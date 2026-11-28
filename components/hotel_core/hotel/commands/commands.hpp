// Chat commands: what a user says in a room starting with ':', as Arcturus's CommandHandler. The line's first word, after the ':',
// is matched against every command's keys whatever its case; a command found, and the user's rank allowed it, runs instead of the
// line being said. A command not found, not allowed, or whose handler declines (returns false) leaves the line to be said, as any
// other. Whispers are never commands.
//
// This is the hotel's plugin API for commands: a command is a table row (its keys, who may use it, a handler), added with
// add_command. Arcturus's own commands are such rows, compiled in (hotel/commands/arcturus*.cpp), on the board as on Linux; a
// plugin adds its rows the same way. Handlers are plain function pointers and rows are plain data, so the table can be given a C ABI
// for plugins loaded at run time without changing what is in it.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "hotel/common/permissions.hpp"

namespace hotel {

struct Hotel;
struct Room;
struct RoomUnit;
struct User;

namespace commands {

// What a handler is given: who said the command, where, and its words. words[0] is the key as said; the rest are Java's
// String.split(" ") of the line: separated at each single space, so two spaces make an empty word, and trailing empty words dropped.
struct Call {
    Hotel& h;
    User& user;
    Room& room;
    RoomUnit& unit;
    std::span<const std::string_view> words;

    // Words past the key, from i (1 is the first): "" past the end.
    std::string_view word(size_t i) const { return i < words.size() ? words[i] : std::string_view{}; }
    size_t size() const { return words.size(); }  // Java's params.length, the key included
};

// Arcturus's Command.handle: true when the command was used, false to have the line said after all.
using Handler = bool (*)(Call& call);

struct Command {
    // Arcturus's permission column (cmd_*), which also names the command's line in :commands (commands.description.<permission>);
    // empty for those everyone may use, which :commands does not list.
    std::string_view permission;
    // Who may use it, by rank: one character per rank, from rank 1, as the permissions table's column has them. '0' no, '1' yes, '2'
    // only where the user has rights (or may place furniture anywhere, or has a group's rights in the room). A rank past the end
    // may not.
    std::string_view ranks;
    std::span<const std::string_view> keys;
    Handler handle;
};

// Every rank may use it.
inline constexpr std::string_view EVERYONE = "1111111";

// The hotel's commands, in the order they were added: a key is looked for in that order, and the first command with it is the one.
class Table {
public:
    void add(const Command& command) { commands_.push_back(&command); }
    // The command with this key (any case), or nullptr.
    const Command* find(std::string_view key) const;
    std::span<const Command* const> all() const { return commands_; }

private:
    std::vector<const Command*> commands_;  // rows live in flash (static tables) or in their plugin, never copied
};

// Adds a command: its row must outlive the hotel (a static table's).
void add_command(Hotel& h, const Command& command);

// Whether the user's rank lets them use the command in this room.
bool allowed(const Command& command, const Room& room, const User& user);

// The line as said (unfiltered, before trailing spaces come off), by a user in their room: true when it was a command, which ran, so
// the line is not said.
bool run(Hotel& h, Room& room, RoomUnit& unit, std::string_view line);

// Arcturus's commands (hotel/commands/arcturus*.cpp), added in the hotel's order.
void add_arcturus_commands(Hotel& h);

// ---- what handlers do, as Arcturus's Habbo ----

constexpr int32_t BUBBLE_ALERT = 1;  // Arcturus's RoomChatMessageBubbles.ALERT

// Habbo.whisper: to the user alone, from their own unit, while they are in a room. Without a bubble, the user's own (chatColor).
void whisper(User& user, std::string_view message, int32_t bubble);
void whisper(User& user, std::string_view message);

// A text of the hotel's (emulator_texts), read from Redis: done runs on the game thread with it, or with "" when the hotel has no
// such text (Arcturus's getValue), and not at all when the user is gone by then.
void with_text(Hotel& h, User& user, std::string key, std::function<void(Hotel&, User&, std::string_view)> done);

// Java's String.replace on every match.
std::string replace(std::string text, std::string_view what, std::string_view with);

}  // namespace commands
}  // namespace hotel
