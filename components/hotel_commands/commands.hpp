// The hotel's chat commands, as Arcturus-Community's, run outside the hotel: clients of its API (hotel/api) that register each command
// they serve with the hotel (commands.proto), as hAPI's plugins register theirs. The hotel matches a line said starting with ':' to
// a command, checks that the user's rank may use it, holds the line, and sends the client that serves it an Invoked; its handler
// takes the line, or gives it back to be said. Anything else is said.
//
// A command is a row (its keys, its permission, a handler) added to a Commands' table; the members' are in arcturus.cpp, the staff's
// in components/hotel_staff, each a client of its own with what it was granted. Everything a handler knows of the hotel, and does to
// it, goes through the hotel's API (hotel/api/client.hpp: c->hotel.rooms.get_unit(...)), and comes back later: a handler asks, and
// carries on in the callback, on the commands' own thread. The table is filled before the first line comes, and read only after.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hotel/api/client.hpp"

namespace commands {

namespace api = hotel::api;
namespace bots = hotel::api::bots;
namespace inventory = hotel::api::inventory;
namespace moderation = hotel::api::moderation;
namespace pets = hotel::api::pets;
namespace rooms = hotel::api::rooms;
namespace settings = hotel::api::settings;
namespace users = hotel::api::users;
namespace wallet = hotel::api::wallet;
using hotel::api::Result;

constexpr int32_t BUBBLE_ALERT = 1;  // Arcturus's RoomChatMessageBubbles.ALERT

// Texts or settings (settings.proto's Values), by key: "" (or the fallback) for one the hotel does not have, or did not answer.
class Values {
public:
    Values() = default;
    explicit Values(const Result<settings::Values>& answer) {
        if (answer) values_ = answer->values;
    }
    std::string_view get(std::string_view key, std::string_view fallback = "") const {
        for (const settings::Value& v : values_)
            if (v.key == key) return v.value;
        return fallback;
    }

private:
    std::vector<settings::Value> values_;
};

// A line being handled: who said it, where, and its words. The handler gives its outcome once (taken, said, or a reply); one that
// does not has taken it. words[0] is the key as said; the rest are Java's String.split(" ") of the line: separated at each single space,
// so two spaces make an empty word, and trailing empty words dropped.
class Call {
public:
    Call(api::Client& hotel, uint32_t line_id, int32_t user_id, int32_t room_id, int32_t rank, std::vector<std::string> words)
        : hotel(hotel), user_id(user_id), room_id(room_id), rank(rank), words(std::move(words)), line_id_(line_id) {}
    ~Call() { taken(); }
    Call(const Call&) = delete;
    Call& operator=(const Call&) = delete;

    api::Client& hotel;
    const int32_t user_id, room_id, rank;
    const std::vector<std::string> words;

    // Words past the key, from i (1 is the first): "" past the end.
    std::string_view word(size_t i) const { return i < words.size() ? std::string_view(words[i]) : std::string_view(); }
    size_t size() const { return words.size(); }  // Java's params.length, the key included

    // Arcturus's handle returning true: the line is not said.
    void taken() { give(api::commands::Outcome::Kind::TAKEN); }
    // Returning false (or throwing): the line is said after all.
    void said() { give(api::commands::Outcome::Kind::SAID); }

    // To the user who said it: a whisper (Arcturus's habbo.whisper, in a bubble when given), an alert (habbo.alert).
    void whisper(std::string_view text, std::optional<int32_t> bubble = std::nullopt) const {
        hotel.rooms.whisper({.user_id = user_id, .text = std::string(text), .bubble = bubble});
    }
    void alert(std::string_view text) const { hotel.users.alert({.user_id = user_id, .text = std::string(text)}); }
    // The texts (emulator_texts) or settings by key, then f with them.
    void texts(std::vector<std::string> keys, std::function<void(const Values&)> f) const {
        hotel.settings.get_texts({.keys = std::move(keys)}, [f](const Result<settings::Values>& v) { f(Values(v)); });
    }
    void settings(std::vector<std::string> keys, std::function<void(const Values&)> f) const {
        hotel.settings.get_settings({.keys = std::move(keys)}, [f](const Result<settings::Values>& v) { f(Values(v)); });
    }

private:
    void give(api::commands::Outcome::Kind kind) {
        if (given_) return;
        given_ = true;
        hotel.commands.outcome({.line_id = line_id_, .kind = kind});
    }
    uint32_t line_id_;
    bool given_ = false;
};

using Handler = void (*)(const std::shared_ptr<Call>& call);

struct Command {
    // Arcturus's permission column (cmd_*), which also names the command's line in :commands (commands.description.<permission>);
    // empty for those everyone may use, which :commands does not list. The hotel checks it (hotel/common/permissions.hpp).
    std::string_view permission;
    // Who may use it, by rank, for a permission the hotel does not have (a plugin's own): one character per rank, from rank 1. '0'
    // no, '1' yes, '2' only where the user has rights (or may place furniture anywhere, or has a group's rights in the room).
    std::string_view ranks;
    std::span<const std::string_view> keys;
    Handler handle;
};

// Every rank may use it.
inline constexpr std::string_view EVERYONE = "1111111";

class Commands {
public:
    // Connected to the hotel's API with what options grants; on a thread of their own, unless options.runs says.
    Commands(hotel::api::Api& api, hotel::api::Local::Options options);
    // Registered with the hotel. The row must outlive this (a static table's).
    void add(const Command& command);
    std::span<const Command* const> all() const { return table_; }
    api::Client& hotel() { return client_; }

private:
    void on_invoked(const api::commands::Invoked& invoked);
    const Command* find(std::string_view key) const;
    api::Client client_;
    std::vector<const Command*> table_;
};

// Arcturus's commands for everyone (arcturus.cpp), added in the hotel's order.
void add_arcturus_commands(Commands& commands);

// What the members' commands may ask of the hotel: reading, and what a member's command does to themselves, their room and their
// things; nothing that moves value, speaks to the whole hotel or sanctions anyone.
hotel::api::Grants member_grants();

// The members' chat commands, Arcturus's, connected to the hotel's API until they are destroyed (before the hotel): what a platform
// makes at start, and keeps.
std::unique_ptr<Commands> start(hotel::api::Api& api, hotel::api::Local::Runs runs = hotel::api::Local::Runs::OwnThread);

// ---- helpers for handlers ----

bool iequals(std::string_view a, std::string_view b);
// Java's String.replace on every match.
std::string replace(std::string text, std::string_view what, std::string_view with);
// Java's Integer.parseInt (and Integer.valueOf): the whole word, an optional sign and digits, in range.
std::optional<int32_t> java_int(std::string_view s);

// A command's keys, as a table row holds them.
template <size_t N>
using Keys = std::array<std::string_view, N>;

}  // namespace commands
