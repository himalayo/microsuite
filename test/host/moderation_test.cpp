// host_test: link hotel_core
// Host tests for moderation (hotel/moderation): a call for help reaching the moderators, picking it up, releasing and closing it; a
// report on an auto-ignore topic handling itself; the sanctions ladder up to a ban that keeps the user out; the room chat log; and
// what is saved of tickets and of a user. Run with scripts/host_test.sh.
#include <cstdint>
#include <string>
#include <vector>

#include "cJSON.h"
#include "helpers.hpp"
#include "hotel/events.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/moderation/record.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/models.hpp"
#include "hotel/moderation/user.hpp"

namespace {

namespace in = hotel::packets::in;
using hotel::Ticket;
using hotel::TicketState;
using hotel::User;

void send_from(int fd, uint16_t header, const std::vector<uint8_t>& body) {
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
    fake::run_posted();
}

std::vector<uint8_t> ints(std::initializer_list<int32_t> v) {
    std::vector<uint8_t> b;
    for (int32_t x : v) put_i32(b, x);
    return b;
}

User* online(int fd, const char* name) {
    CHECK(login(fd, token_for(name)));
    fake::run_posted();
    User* u = g_hotel.users.find_by_username(name);
    CHECK(u != nullptr);
    if (u) u->nux = false;  // no tour
    return u;
}

// A moderator: rank 7, logged in again so the mod tool comes with the login.
User* moderator(int fd, const char* name) {
    User* u = online(fd, name);
    if (!u) return nullptr;
    u->set_rank(*hotel::find_rank(7));
    end({fd});
    fake::sent.clear();
    return online(fd, name);
}

hotel::Room* room_of(User& owner, const char* name) {
    static auto model = [] {
        auto m = hotel::RoomModel::parse("mod_model", "1|0|2|0|x0x\r\n000\r\n000");
        hotel::cache_room_model(m);
        return m;
    }();
    hotel::Room* r = g_hotel.rooms.create(owner.id, owner.username(), name, "", "mod_model", 1, 25, 0);
    CHECK(r != nullptr);
    if (r) r->active = true;
    return r;
}

void enter(int fd, const hotel::Room& room) {
    std::vector<uint8_t> b = ints({room.id});
    put_str(b, "");
    send_from(fd, in::ROOM_ENTER, b);
    send_from(fd, in::ROOM_ENTRY_DATA, {});
}

// [str message][int32 topic][int32 user][int32 room][int32 0]
void report(int fd, int32_t topic, int32_t user, int32_t room) {
    std::vector<uint8_t> b;
    put_str(b, "he is rude");
    for (int32_t x : {topic, user, room, 0}) put_i32(b, x);
    send_from(fd, in::CALL_FOR_HELP, b);
}

// The ticket the last IssueInfo to fd was about: {id, state, picker}.
struct Issue {
    int32_t id = -1, state = -1, mod = -2;
};
Issue issue_sent_to(int fd) {
    Issue i;
    const fake::Sent* s = sent_with(fd, out::ISSUE_INFO);
    if (!s) return i;
    BodyReader r{s->bytes};
    i.id = r.i32();
    i.state = r.i32();
    r.i32(), r.i32(), r.i32(), r.i32(), r.i32(), r.i32(), r.str(), r.i32(), r.str();
    i.mod = r.i32();
    return i;
}

hotel::Ticket* only_ticket() {
    for (Ticket& t : g_hotel.moderation.tickets.all()) return &t;
    return nullptr;
}

void tickets() {
    begin();
    User* mod = moderator(90, "mia");
    CHECK(mod && sent_with(90, out::MODERATOR_INIT));
    User* ann = online(91, "amy");
    User* ben = online(92, "bob");
    if (!mod || !ann || !ben) return end({90, 91, 92});
    // Reports on a topic for the moderators: the reporter is told it arrived, the moderators get it.
    report(91, 4, ben->id, 0);
    CHECK(sent_with(91, out::CALL_FOR_HELP_RESULT));
    const Issue made = issue_sent_to(90);
    CHECK(made.state == int32_t(TicketState::Open) && made.mod == -1);
    CHECK(!sent_with(92, out::ISSUE_INFO));  // users don't
    CHECK(moderation_of(*ann).calls_for_help == 1);
    // One call at a time: another shows the open one.
    report(91, 4, ben->id, 0);
    CHECK(sent_with(91, out::PENDING_CALLS_FOR_HELP) && g_hotel.moderation.tickets.size() == 1);
    // A user cannot pick it up; the moderator can, release it and pick it up again.
    send_from(92, in::MODTOOL_PICK_TICKETS, ints({1, made.id, 0, 0, 0}));
    CHECK(only_ticket() && only_ticket()->state == TicketState::Open);
    send_from(90, in::MODTOOL_PICK_TICKETS, ints({1, made.id, 0, 0, 0}));
    CHECK(issue_sent_to(90).mod == mod->id && only_ticket()->state == TicketState::Picked);
    send_from(90, in::MODTOOL_PICK_TICKETS, ints({1, made.id, 0, 0, 0}));  // already picked: shown again, with an alert
    CHECK(sent_with(90, out::ISSUE_INFO) && sent_with(90, out::GENERIC_ALERT));
    send_from(90, in::MODTOOL_RELEASE_TICKETS, ints({1, made.id}));
    CHECK(issue_sent_to(90).mod == 0 && only_ticket()->state == TicketState::Open);
    send_from(90, in::MODTOOL_PICK_TICKETS, ints({1, made.id, 0, 0, 0}));
    // Closed as handled: the reporter is told, the moderators see it closed, it is gone.
    send_from(90, in::MODTOOL_CLOSE_TICKETS, ints({3, 1, made.id}));
    CHECK(sent_with(91, out::ISSUE_CLOSE_NOTIFICATION));
    CHECK(issue_sent_to(90).state == int32_t(TicketState::Closed) && g_hotel.moderation.tickets.size() == 0);
    // A report on someone offline is dropped.
    end({92});
    report(91, 4, ben->id, 0);
    CHECK(g_hotel.moderation.tickets.size() == 0);
    end({90, 91});
}

void self_handled() {
    begin();
    User* mod = moderator(93, "max");
    User* ann = online(94, "ada");
    User* ben = online(95, "bea");
    if (!mod || !ann || !ben) return end({93, 94, 95});
    report(94, 1, ben->id, 0);  // cyber.sextalk: auto-ignore
    CHECK(g_hotel.moderation.tickets.size() == 1);
    const int64_t now = core::now_us() / core::US_PER_S;
    fake::sent.clear();
    g_hotel.events.publish(g_hotel, hotel::Housekeeping{now + 10});  // not yet
    CHECK(g_hotel.moderation.tickets.size() == 1 && !ann->ignores(*ben));
    g_hotel.events.publish(g_hotel, hotel::Housekeeping{now + 31});
    fake::run_posted();
    CHECK(g_hotel.moderation.tickets.size() == 0 && ann->ignores(*ben));
    CHECK(sent_with(94, out::IGNORE_RESULT) && sent_with(94, out::ISSUE_CLOSE_NOTIFICATION));
    CHECK(issue_sent_to(93).state == int32_t(TicketState::Closed));
    // One picked up in time is the moderators'.
    report(94, 2, ben->id, 0);
    const Issue made = issue_sent_to(93);
    send_from(93, in::MODTOOL_PICK_TICKETS, ints({1, made.id, 0, 0, 0}));
    g_hotel.events.publish(g_hotel, hotel::Housekeeping{now + 3600});
    CHECK(g_hotel.moderation.tickets.size() == 1);
    send_from(93, in::MODTOOL_CLOSE_TICKETS, ints({1, 1, made.id}));
    CHECK(g_hotel.moderation.tickets.size() == 0);
    end({93, 94, 95});
}

void sanction(int fd, int32_t target, uint16_t header) {
    std::vector<uint8_t> b = ints({target});
    put_str(b, "behave");
    put_i32(b, 4);
    if (header == in::MODTOOL_SANCTION_BAN) {
        put_i32(b, 0);
        b.push_back(0);
    }
    send_from(fd, header, b);
}

void sanctions_ladder() {
    begin();
    User* mod = moderator(96, "moe");
    User* ann = online(97, "ari");
    if (!mod || !ann) return end({96, 97});
    // First an alert, whatever was chosen.
    sanction(96, ann->id, in::MODTOOL_SANCTION_MUTE);
    CHECK(sent_with(97, out::GENERIC_ALERT) && moderation_of(*ann).sanctions.size() == 1);
    // Then a mute of an hour.
    sanction(96, ann->id, in::MODTOOL_SANCTION_ALERT);
    CHECK(sent_with(97, out::MUTED_WHISPER) && hotel::mute_left(*ann) == 3600);
    CHECK(moderation_of(*ann).last()->level == 2 && moderation_of(*ann).last()->muted);
    // A muted user may not call for help.
    report(97, 4, mod->id, 0);
    CHECK(sent_with(97, out::CALL_FOR_HELP_DISABLED) && g_hotel.moderation.tickets.size() == 0);
    // The sanction status shows it, and the ban that comes next.
    send_from(97, in::SANCTION_STATUS, {});
    const fake::Sent* s = sent_with(97, out::SANCTION_STATUS);
    CHECK(s != nullptr);
    if (s) {
        BodyReader r{s->bytes};
        CHECK(r.boolean() && r.boolean() && r.str() == "MUTE" && r.i32() == 1);
        r.i32(), r.str(), r.str(), r.i32();
        CHECK(r.str() == "BAN" && r.i32() == 18);
    }
    // Then a ban of 18 hours: out, and kept out.
    sanction(96, ann->id, in::MODTOOL_SANCTION_BAN);
    CHECK(!fake::closed.empty() && moderation_of(*ann).bans == 1);
    CHECK(moderation_of(*ann).banned(core::now_us() / core::US_PER_S + 17 * 3600));
    CHECK(!moderation_of(*ann).banned(core::now_us() / core::US_PER_S + 18 * 3600));
    end({97});
    CHECK(!login(97, token_for("ari")));
    end({96, 97});
    moderation_of(*ann) = {};  // for the tests after
}

void chat_log() {
    begin();
    User* mod = moderator(98, "mel");
    User* ann = online(99, "ana");
    if (!mod || !ann) return end({98, 99});
    hotel::Room* room = room_of(*ann, "Ana's");
    if (!room) return end({98, 99});
    enter(99, *room);
    std::vector<uint8_t> b;
    put_str(b, "hello there");
    put_i32(b, 0);
    send_from(99, in::TALK, b);
    send_from(98, in::MODTOOL_ROOM_CHATLOG, ints({0, room->id}));
    const fake::Sent* s = sent_with(98, out::ROOM_CHATLOG);
    CHECK(s != nullptr);
    if (s) {
        BodyReader r{s->bytes};
        CHECK(r.b[r.pos] == 1);  // a room's chat
        r.pos++;
        const int16_t context = r.i16();
        CHECK(context == 2);
        r.str(), r.pos++, r.str(), r.str(), r.pos++, r.i32();
        CHECK(r.i16() == 1);
        r.str();
        CHECK(r.i32() == ann->id && r.str() == "ana" && r.str() == "hello there");
    }
    // A user cannot read it.
    send_from(99, in::MODTOOL_ROOM_CHATLOG, ints({0, room->id}));
    CHECK(!sent_with(99, out::ROOM_CHATLOG));
    const int32_t room_id = room->id;
    end({98, 99});
    CHECK(g_hotel.rooms.remove(room_id));
    CHECK(g_hotel.moderation.chat.of_room(room_id).empty() && g_hotel.moderation.chat.of_user(ann->id).empty());
}

void records() {
    begin();
    Ticket* t = g_hotel.moderation.tickets.create(core::now_us() / core::US_PER_S);
    CHECK(t != nullptr);
    if (!t) return;
    t->type = hotel::TicketType::Im;
    t->category = 5;
    t->sender_id = 1;
    t->sender_name = "a";
    t->reported_id = 2;
    t->message = "rude";
    t->chat.push_back({2, "b", "you smell"});
    cJSON* o = cJSON_CreateObject();
    hotel::ticket_to_record(*t, o);
    Ticket back;
    hotel::ticket_from_record(g_hotel, o, back);
    cJSON_Delete(o);
    CHECK(back.type == hotel::TicketType::Im && back.category == 5 && back.message == "rude" && back.state == TicketState::Open);
    CHECK(back.chat.size() == 1 && back.chat[0].message == "you smell" && back.created_s == t->created_s);
    g_hotel.moderation.tickets.close(t->id);

    User* u = online(100, "ivy");
    if (!u) return end({100});
    const int64_t now = core::now_us() / core::US_PER_S;
    moderation_of(*u).sanctions.push_back({2, now + 100, "why", 0, true, now + 50});
    moderation_of(*u).banned_until_s = now + 7;
    moderation_of(*u).bans = 3;
    moderation_of(*u).calls_for_help = 4;
    cJSON* rec = cJSON_CreateObject();
    g_hotel.events.publish(g_hotel, hotel::UserSaving{*u, rec});
    const hotel::UserModeration saved = moderation_of(*u);
    moderation_of(*u) = {};
    g_hotel.events.publish(g_hotel, hotel::UserLoading{*u, rec});
    cJSON_Delete(rec);
    const auto& m = moderation_of(*u);
    CHECK(m.sanctions.size() == 1 && m.sanctions[0].level == 2 && m.sanctions[0].muted && m.sanctions[0].reason == "why");
    CHECK(m.sanctions[0].probation_until_s == now + 100 && m.sanctions[0].mute_until_s == now + 50);
    CHECK(m.sanctions[0].trade_locked_until_s == 0);
    CHECK(m.banned_until_s == saved.banned_until_s && m.bans == 3 && m.calls_for_help == 4);
    moderation_of(*u) = {};
    end({100});
}

}  // namespace

int main() {
    return run_tests({{"tickets", tickets},
                      {"self_handled", self_handled},
                      {"sanctions_ladder", sanctions_ladder},
                      {"chat_log", chat_log},
                      {"records", records}});
}
