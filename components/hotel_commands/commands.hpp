// The hotel's chat commands, as Arcturus-Community's CommandHandler, run outside the hotel: a client of its API (hotel/api) that
// intercepts every line said starting with ':' (rooms.Intercept) and gives each its verdict, taken or said. The line's first word,
// after the ':', is matched against every command's keys whatever its case; a command found, that the user's rank may use, takes
// the line, unless its handler gives it back. Anything else is said.
//
// A command is a row (its keys, who may use it, a handler) added to the table; Arcturus's own are in arcturus.cpp. Everything a
// handler knows of the hotel, and does to it, goes through the Client (client.hpp), and comes back later: a handler asks, and
// carries on in the callback. The table is filled before the first line comes, and read only after.
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "client.hpp"

namespace commands {

// A line being handled: who said it, where, and its words. The handler gives its verdict once (taken, or said); one that does
// not has taken it. words[0] is the key as said; the rest are Java's String.split(" ") of the line: separated at each single space,
// so two spaces make an empty word, and trailing empty words dropped.
class Call {
public:
    Call(Client& hotel, uint32_t line_id, int32_t user_id, int32_t room_id, int32_t rank, std::vector<std::string> words)
        : hotel(hotel), user_id(user_id), room_id(room_id), rank(rank), words(std::move(words)), line_id_(line_id) {}
    ~Call() { taken(); }
    Call(const Call&) = delete;
    Call& operator=(const Call&) = delete;

    Client& hotel;
    const int32_t user_id, room_id, rank;
    const std::vector<std::string> words;

    // Words past the key, from i (1 is the first): "" past the end.
    std::string_view word(size_t i) const { return i < words.size() ? std::string_view(words[i]) : std::string_view(); }
    size_t size() const { return words.size(); }  // Java's params.length, the key included

    // Arcturus's handle returning true: the line is not said.
    void taken() { give(true); }
    // Returning false (or throwing): the line is said after all.
    void said() { give(false); }

private:
    void give(bool taken) {
        if (given_) return;
        given_ = true;
        hotel.verdict(line_id_, taken);
    }
    uint32_t line_id_;
    bool given_ = false;
};

using Handler = void (*)(const std::shared_ptr<Call>& call);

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

class Commands {
public:
    // Connected to the hotel's API, intercepting what is said starting with ':'; on a thread of their own, unless runs says.
    explicit Commands(hotel::api::Api& api, hotel::api::Local::Runs runs = hotel::api::Local::Runs::OwnThread);
    // The row must outlive this (a static table's). Looked for in the order added: the first command with a key is the one.
    void add(const Command& command) { table_.push_back(&command); }
    std::span<const Command* const> all() const { return table_; }
    Client& hotel() { return client_; }

private:
    void on_line(uint32_t line_id, int32_t user_id, int32_t room_id, std::string text);
    const Command* find(std::string_view key) const;
    Client client_;
    std::vector<const Command*> table_;
};

// Arcturus's commands (arcturus.cpp), added in the hotel's order.
void add_arcturus_commands(Commands& commands);

// The chat commands, Arcturus's, connected to the hotel's API until they are destroyed (before the hotel): what a platform makes at
// start, and keeps.
std::unique_ptr<Commands> start(hotel::api::Api& api, hotel::api::Local::Runs runs = hotel::api::Local::Runs::OwnThread);

// ---- helpers for handlers ----

bool iequals(std::string_view a, std::string_view b);
// Java's String.replace on every match.
std::string replace(std::string text, std::string_view what, std::string_view with);

}  // namespace commands
