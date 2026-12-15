// host_test: link hotel_core, own redis
// Host tests for the chat commands (components/hotel_commands), a client of the hotel's API: a line read as Arcturus's
// CommandHandler reads it (its key in any case, Java's split, whispers never), who may use one, a plugin's command added to the
// table, and some of Arcturus's own with their texts from fake_redis.hpp's Redis. Run with scripts/host_test.sh.
#include <memory>
#include <string>
#include <vector>

#include "fake_redis.hpp"
#include "helpers.hpp"
#include "commands.hpp"
#include "hotel/rooms/models.hpp"

namespace {

namespace in = hotel::packets::in;
using hotel::User;

void send_from(int fd, uint16_t header, const std::vector<uint8_t>& body) {
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
    fake::run_posted();
}

User* online(int fd, const char* name) {
    CHECK(login(fd, token_for(name)));
    fake::run_posted();
    fake_redis::answer_all(false);  // what logging in asked
    User* u = g_hotel.users.find_by_username(name);
    CHECK(u != nullptr);
    if (u) u->nux = false;
    return u;
}

hotel::Room* room_of(User& owner) {
    static auto model = [] {
        auto m = hotel::RoomModel::parse("commands_model", "0|0|2|0|00000\r\n00000\r\n00000");
        hotel::cache_room_model(m);
        return m;
    }();
    CHECK(model != nullptr);
    hotel::Room* r = g_hotel.rooms.create(owner.id, owner.username(), "Commands", "", "commands_model", 1, 25, 0);
    CHECK(r != nullptr);
    if (r) r->active = true;
    return r;
}

void enter(int fd, const hotel::Room& room) {
    std::vector<uint8_t> b = i32_body(room.id);
    put_str(b, "");
    send_from(fd, in::ROOM_ENTER, b);
    send_from(fd, in::ROOM_ENTRY_DATA, {});
}

// The line said (or whispered), with Redis answering what it asks from the texts.
void say(int fd, std::string_view line, uint16_t header = in::TALK) {
    std::vector<uint8_t> b;
    put_str(b, line);
    put_i32(b, 0);
    send_from(fd, header, b);
    fake_redis::answer_all();
    fake::run_posted();
}

// The text of the first chat packet with this header sent to fd, or "(none)".
std::string chat_to(int fd, uint16_t header) {
    const fake::Sent* s = sent_with(fd, header);
    if (!s) return "(none)";
    BodyReader r{s->bytes};
    r.i32();
    return r.str();
}

// ---- a plugin's command ----

int g_echoed = 0;
std::string g_words;

void echo(const std::shared_ptr<commands::Call>& c) {
    g_echoed++;
    g_words.clear();
    for (size_t i = 0; i < c->size(); i++) g_words += "[" + std::string(c->word(i)) + "]";
    if (c->word(1) == "decline") c->said();  // declined: the line is said after all
}

constexpr std::string_view ECHO_KEYS[] = {"echo", "repeat"};
constexpr commands::Command ECHO{"cmd_echo", commands::EVERYONE, ECHO_KEYS, echo};
constexpr std::string_view RIGHTS_KEYS[] = {"rightsonly"};
constexpr commands::Command RIGHTS_ONLY{"cmd_rightsonly", "2222221", RIGHTS_KEYS, echo};
constexpr std::string_view STAFF_KEYS[] = {"staffonly"};
constexpr commands::Command STAFF_ONLY{"cmd_staffonly", "0000001", STAFF_KEYS, echo};

// The chat commands, connected to the test's hotel as a platform connects them, with the test's own rows after Arcturus's.
commands::Commands& chat_commands() {
    static const std::unique_ptr<commands::Commands> c = [] {
        std::unique_ptr<commands::Commands> made = commands::start(g_hotel.api, hotel::api::Local::Runs::Posted);
        for (const auto* row : {&ECHO, &RIGHTS_ONLY, &STAFF_ONLY}) made->add(*row);
        return made;
    }();
    return *c;
}

void reading_lines() {
    begin();
    chat_commands();
    User* ann = online(90, "ann");
    User* ben = online(91, "ben");
    if (!ann || !ben) return end({90, 91});
    hotel::Room* room = room_of(*ann);
    if (!room) return end({90, 91});
    enter(90, *room);
    enter(91, *room);

    // A command: run instead of said, and the room sees the user stop typing.
    g_echoed = 0;
    say(90, ":echo a  b ");
    CHECK(g_echoed == 1 && g_words == "[echo][a][][b]");  // Java's split: two spaces an empty word, the trailing one dropped
    CHECK(chat_to(91, out::ROOM_USER_TALK) == "(none)" && sent_with(91, out::ROOM_USER_TYPING));
    say(90, ":REPEAT");  // any key, in any case
    CHECK(g_echoed == 2 && g_words == "[REPEAT]");
    say(90, ":echo decline");  // the handler declines: said
    CHECK(g_echoed == 3 && chat_to(91, out::ROOM_USER_TALK) == ":echo decline");
    say(90, "echo");
    say(90, ": echo");
    say(90, ":");
    CHECK(g_echoed == 3);  // no ':', a space after it, nothing after it: no command
    CHECK(chat_to(91, out::ROOM_USER_TALK) == ":");
    say(90, ":nosuch");
    CHECK(chat_to(91, out::ROOM_USER_TALK) == ":nosuch");
    say(90, ":echo", in::SHOUT);  // shouted: a command too
    CHECK(g_echoed == 4);
    {
        std::vector<uint8_t> b;
        put_str(b, "ann :echo");
        put_i32(b, 0);
        send_from(91, in::WHISPER, b);  // whispered: never
        CHECK(g_echoed == 4);
    }

    // Who may: '2' where they have rights, '0' never.
    say(91, ":rightsonly");
    CHECK(g_echoed == 4 && chat_to(90, out::ROOM_USER_TALK) == ":rightsonly");
    say(90, ":rightsonly");
    CHECK(g_echoed == 5);
    say(90, ":staffonly");
    CHECK(g_echoed == 5 && chat_to(91, out::ROOM_USER_TALK) == ":staffonly");
    end({90, 91});
}

// ---- Arcturus's ----

void arcturus_commands() {
    begin();
    chat_commands();
    fake_redis::hashes["texts"] = {
        {"commands.succes.cmd_diagonal.disabled", "You can no longer walk diagonally!"},
        {"commands.succes.cmd_diagonal.enabled", "You can now walk diagonally!"},
        {"commands.succes.cmd_mute_bots.ignored", "You are now ignoring bots."},
        {"commands.succes.cmd_mute_bots.unignored", "You are no longer ignoring bots."},
        {"commands.error.cmd_allow_trading.forgot_username", "Please specify the user to enable / disable trading for."},
        {"commands.succes.cmd_allow_trading.disabled", "Trading has been disabled for %username%!"},
        {"generic.yes", "Yes"},
        {"generic.no", "No"},
        {"commands.succes.cmd_empty.verify", "Type :empty %generic.yes% to continue!"},
    };
    User* ann = online(92, "ann");
    User* ben = online(93, "ben");
    if (!ann || !ben) return end({92, 93});
    hotel::Room* room = room_of(*ann);
    if (!room) return end({92, 93});
    enter(92, *room);
    enter(93, *room);
    hotel::RoomUnit* unit = room->unit_of(*ann);
    if (!unit) return end({92, 93});

    say(92, ":sit");
    CHECK(unit->sitting && sent_with(93, out::ROOM_USER_STATUS));
    say(92, ":stand");
    CHECK(!unit->sitting);

    // :diagonal: the room's owner only; anyone else says it.
    say(93, ":diagonal");
    CHECK(room->move_diagonally && chat_to(92, out::ROOM_USER_TALK) == ":diagonal");
    say(92, ":diagonal");
    CHECK(!room->move_diagonally && chat_to(92, out::ROOM_USER_WHISPER) == "You can no longer walk diagonally!");
    CHECK(chat_to(93, out::ROOM_USER_WHISPER) == "(none)");  // to the user alone
    say(92, ":diagonal");
    CHECK(room->move_diagonally && chat_to(92, out::ROOM_USER_WHISPER) == "You can now walk diagonally!");

    say(93, ":mutebots");
    CHECK(ben->settings.ignore_bots && chat_to(93, out::ROOM_USER_WHISPER) == "You are now ignoring bots.");
    say(93, ":ignore_bots");
    CHECK(!ben->settings.ignore_bots && chat_to(93, out::ROOM_USER_WHISPER) == "You are no longer ignoring bots.");

    // :tradelock, by anyone, of anyone, by name in any case.
    say(92, ":tradelock");
    CHECK(chat_to(92, out::ROOM_USER_WHISPER) == "Please specify the user to enable / disable trading for.");
    say(92, ":tradelock BEN no");
    CHECK(!ben->can_trade && chat_to(92, out::ROOM_USER_WHISPER) == "Trading has been disabled for BEN!" && sent_with(93, out::USER_PERKS));
    say(92, ":tradelock ben yes");
    CHECK(ben->can_trade);

    // :empty without "Yes", exactly: the warning, the inventory kept.
    say(93, ":empty yes!");
    CHECK(chat_to(93, out::ROOM_USER_WHISPER) == "Type :empty Yes to continue!");

    // A word that is no number: said.
    say(92, ":enable x");
    CHECK(chat_to(93, out::ROOM_USER_TALK) == ":enable x");
    say(92, ":enable 4");
    CHECK(unit->effect == 4 && sent_with(93, out::ROOM_USER_EFFECT));
    end({92, 93});
    fake_redis::hashes.erase("texts");
}

}  // namespace

int main() {
    return run_tests({{"reading_lines", reading_lines}, {"arcturus_commands", arcturus_commands}});
}
