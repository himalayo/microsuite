// host_test: link hotel_core
// Wired (hotel/wired/): what a room's wired hears is heard on its next wired tick, never in place; a stack's run (wired.Run) matches
// a trigger and its conditions, then carries out what its effects planned; a delayed effect runs on its own when due; and the
// room's queue is bounded.
#include <map>
#include <string>
#include <vector>

#include "core/redis.hpp"
#include "helpers.hpp"
#include "hotel/items/definitions.hpp"
#include "hotel/wired/engine.hpp"
#include "hotel/wired/state.hpp"

namespace {

namespace in = hotel::packets::in;

constexpr int32_t BUBBLE_WIRED = 34;

// A floor item's definition, as Redis has furni:<id> (scripts/load_furniture.py), with the interaction given: a wired box, or not.
hotel::items::Definition definition(int32_t id, const char* interaction, const char* stack_height = "1.00") {
    const std::map<std::string, std::string> row{
        {"sprite_id", std::to_string(id)}, {"public_name", interaction}, {"item_name", interaction}, {"type", "s"}, {"width", "1"},
        {"length", "1"}, {"stack_height", stack_height}, {"allow_stack", "1"}, {"allow_sit", "0"}, {"allow_lay", "0"},
        {"allow_walk", "0"}, {"allow_gift", "1"}, {"allow_trade", "1"}, {"allow_recycle", "0"}, {"allow_marketplace_sell", "0"},
        {"allow_inventory_stack", "1"}, {"interaction_type", interaction}, {"interaction_modes_count", "2"}, {"vending_ids", "0"},
        {"multiheight", ""}, {"customparams", ""}, {"effect_id_male", "0"}, {"effect_id_female", "0"}, {"clothing_on_walk", ""}};
    core::resp::Reply reply;
    reply.type = core::resp::Reply::Type::Array;
    for (std::string_view field : hotel::items::FIELDS) {
        core::resp::Reply value;
        if (const auto it = row.find(std::string(field)); it != row.end()) value.type = core::resp::Reply::Type::Bulk, value.str = it->second;
        reply.items.push_back(std::move(value));
    }
    return hotel::items::ItemDefinition::parse(id, reply);
}

struct Whisper {
    int32_t unit = -1;
    std::string text;
    int32_t bubble = -1;
};

// Every whisper sent to the connection since the last clear, in order.
std::vector<Whisper> whispers_to(int fd) {
    std::vector<Whisper> found;
    for (const fake::Sent& s : fake::sent) {
        if (s.conn != fd || header_of(s) != out::ROOM_USER_WHISPER) continue;
        BodyReader r{s.bytes};
        Whisper w;
        w.unit = r.i32();
        w.text = r.str();
        r.i32();
        w.bubble = r.i32();
        found.push_back(w);
    }
    return found;
}

// The wired's own whispers to the connection: those in its bubble.
std::vector<Whisper> wired_whispers_to(int fd) {
    std::vector<Whisper> found;
    for (const Whisper& w : whispers_to(fd))
        if (w.bubble == BUBBLE_WIRED) found.push_back(w);
    return found;
}

// The items whose state went to the connection, in order.
std::vector<int32_t> states_to(int fd) {
    std::vector<int32_t> ids;
    for (const fake::Sent& s : fake::sent)
        if (s.conn == fd && header_of(s) == out::ITEM_STATE) ids.push_back(BodyReader{s.bytes}.i32());
    return ids;
}

void send_from(int fd, uint16_t header, const std::vector<uint8_t>& body) {
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
    fake::run_posted();
}

void say(int fd, std::string_view text) {
    std::vector<uint8_t> b;
    put_str(b, text);
    put_i32(b, 0);
    send_from(fd, in::TALK, b);
}

void tick() {
    fake::sent.clear();
    hotel::tick_wired(g_hotel);
    fake::run_posted();
}

bool talked_to(int fd) {
    for (const fake::Sent& s : fake::sent)
        if (s.conn == fd && header_of(s) == out::ROOM_USER_TALK) return true;
    return false;
}

void runs() {
    auto model = hotel::RoomModel::parse("wired_model", "0|0|2|0|00000\r\n00000\r\n00000");
    CHECK(model != nullptr);
    if (!model) return;
    hotel::cache_room_model(model);
    begin();
    CHECK(login(82, token_for("erin")));
    CHECK(login(83, token_for("frank")));
    fake::run_posted();
    hotel::User* erin = g_hotel.users.find_by_username("erin");
    hotel::User* frank = g_hotel.users.find_by_username("frank");
    CHECK(erin && frank);
    if (!erin || !frank) return end({82, 83});
    hotel::Room* room = g_hotel.rooms.create(erin->id, erin->username(), "Wired", "", "wired_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({82, 83});
    CHECK(!hotel::hear_wired(g_hotel, room->id, hotel::WiredEvent::said(0, "hello")));  // nobody in it: nothing to hear
    std::vector<uint8_t> enter = i32_body(room->id);
    put_str(enter, "");
    for (int fd : {82, 83}) {
        send_from(fd, in::ROOM_ENTER, enter);
        send_from(fd, in::ROOM_ENTRY_DATA, {});
    }
    const hotel::RoomUnit* f = room->unit_of(*frank);
    CHECK(erin->room == room && f);
    if (!f) return end({82, 83});
    const int32_t frank_unit = f->id;

    const auto trigger_def = definition(9001, "wf_trg_says_something");
    const auto effect_def = definition(9002, "wf_act_show_message");
    const auto condition_def = definition(9003, "wf_cnd_has_furni_on");
    const auto chair_def = definition(9004, "default");
    CHECK(trigger_def && effect_def && condition_def && chair_def);
    if (!trigger_def || !effect_def || !condition_def || !chair_def) return end({82, 83});
    const auto place = [room](int32_t id, const hotel::items::Definition& d, int32_t x, int32_t y, double z = 0) {
        hotel::RoomItem item;
        item.id = id, item.definition_id = d->id(), item.definition = d, item.x = x, item.y = y, item.z = z;
        CHECK(room->items.push_back(std::move(item)));
    };
    hotel::RoomWired& w = hotel::wired_of(*room);
    place(1001, trigger_def, 1, 1);
    place(1002, effect_def, 1, 1);
    w.boxes[1001].ints = {0};
    w.boxes[1001].text = "hello";
    w.boxes[1002].text = "hi %user%";

    // The line is claimed (the room hears nothing; frank alone sees it), and nothing else happens before the wired's tick.
    say(83, "well HELLO there");
    CHECK(!talked_to(82) && !talked_to(83));
    CHECK(whispers_to(83).size() == 1 && whispers_to(83)[0].text == "well HELLO there" && wired_whispers_to(83).empty());
    CHECK(w.queue.size() == 1);
    // On it: the stack runs, frank is whispered, and the trigger and then the effect flash.
    tick();
    CHECK(wired_whispers_to(83).size() == 1 && wired_whispers_to(83)[0].text == "hi frank" && wired_whispers_to(83)[0].unit == frank_unit);
    CHECK(wired_whispers_to(82).empty());
    CHECK((states_to(82) == std::vector<int32_t>{1001, 1002}));
    CHECK(w.queue.empty() && g_hotel.wired.busy.empty());
    tick();  // nothing more
    CHECK(fake::sent.empty());

    // A line the trigger does not hear is said, and sets nothing off.
    say(83, "goodbye");
    CHECK(talked_to(82));
    tick();
    CHECK(wired_whispers_to(83).empty() && states_to(82).empty());

    // A condition that does not hold: the line is said (no stack would run), and the trigger alone flashes.
    place(1003, condition_def, 1, 1);
    place(1004, chair_def, 3, 1);
    w.boxes[1003].ints = {0};
    w.boxes[1003].items = {1004};
    say(83, "hello");
    CHECK(talked_to(82));
    tick();
    CHECK(wired_whispers_to(83).empty() && (states_to(82) == std::vector<int32_t>{1001}));
    // With something on the chair, it holds.
    place(1005, chair_def, 3, 1, 1.0);
    say(83, "hello");
    CHECK(!talked_to(82));
    tick();
    CHECK(wired_whispers_to(83).size() == 1 && (states_to(82) == std::vector<int32_t>{1001, 1002}));

    // A delay, in half seconds: the effect waits, then runs on its own, for who set it off.
    w.boxes[1002].delay = 2;
    say(83, "hello");
    tick();
    CHECK(wired_whispers_to(83).empty() && w.delayed.size() == 1 && (states_to(82) == std::vector<int32_t>{1001}));
    fake::now_us += 999'000;
    tick();
    CHECK(wired_whispers_to(83).empty() && w.delayed.size() == 1);
    fake::now_us += 1'000;
    tick();
    CHECK(wired_whispers_to(83).size() == 1 && wired_whispers_to(83)[0].text == "hi frank" && w.delayed.empty());
    CHECK((states_to(82) == std::vector<int32_t>{1002}));
    w.boxes[1002].delay = 0;

    // Who set it off left before the tick: they are whispered nothing.
    say(83, "hello");
    CHECK(w.queue.size() == 1);
    send_from(83, in::HOTEL_VIEW, {});
    tick();
    CHECK(wired_whispers_to(83).empty());

    // The queue is bounded: past core::WIRED_MAX_QUEUED, an event is dropped.
    for (size_t i = 0; i < core::WIRED_MAX_QUEUED; i++) CHECK(hotel::hear_wired(g_hotel, room->id, hotel::WiredEvent::said(0, "x")));
    CHECK(!hotel::hear_wired(g_hotel, room->id, hotel::WiredEvent::said(0, "x")));
    while (!w.queue.empty()) tick();

    end({82, 83});
}

}  // namespace

int main() {
    return run_tests({
        {"runs", runs},
    });
}
