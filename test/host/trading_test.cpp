// host_test: link hotel_core, own redis
// Trading (hotel/trading/trading.hpp), against a client that is out to scam: each test is a trick a modified client can play with
// the trade packets, in an order Nitro's window would never send them, and what must hold anyway. Nothing changes hands but what
// both sides last accepted and confirmed; nothing is lost, and nothing is had twice. Item definitions are fake_redis.hpp's. Run with
// scripts/host_test.sh.
#include <algorithm>
#include <string>
#include <vector>

#include "fake_redis.hpp"
#include "helpers.hpp"
#include "hotel/persist/persist.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/trading/trading.hpp"

namespace {

namespace in = hotel::packets::in;

constexpr int32_t CHAIR = 30, THRONE = 31, LAMP = 32, NOTE = 1, COINS = 40;  // tradeable but the note; the coins are 50 credits
constexpr int SCAMMER = 130, VICTIM = 131, OTHER = 132;

// A packet from fd and what it posted, Redis not answered yet.
void send_only(int fd, uint16_t header, const std::vector<uint8_t>& body = {}) {
    CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
    fake::run_posted();
}

// A packet from fd, then whatever it posted and asked Redis (item definitions), all answered.
void send_from(int fd, uint16_t header, const std::vector<uint8_t>& body = {}) {
    send_only(fd, header, body);
    fake_redis::answer_all();
}

std::vector<uint8_t> ids_body(std::initializer_list<int32_t> ids) {
    std::vector<uint8_t> b;
    put_i32(b, int32_t(ids.size()));
    for (const int32_t id : ids) put_i32(b, id);
    return b;
}

struct Scene {
    hotel::User* scammer = nullptr;
    hotel::User* victim = nullptr;
    hotel::User* other = nullptr;
    hotel::Room* room = nullptr;
    bool ok() const { return scammer && victim && other && room; }
    int32_t unit(const hotel::User* u) const { return room->unit_of(*u)->id; }
    hotel::Trade* trade() const { return g_hotel.trades.empty() ? nullptr : &g_hotel.trades.front(); }
    // The scammer opens a trade with the victim.
    void open() const {
        scammer->last_trade_s = victim->last_trade_s = 0;  // past the cooldown
        send_from(SCAMMER, in::TRADE_OPEN, i32_body(unit(victim)));
    }
};

// The users told saved (UserChanged with changed::SAVED, which the saver writes), since the test cleared it.
std::vector<int32_t> g_saved;

bool has(const hotel::User* u, int32_t item) { return u->inventory.items.find(item) != nullptr; }

size_t traded_count(const Scene& s, int side) { return s.trade() ? s.trade()->sides[size_t(side)].items.size() : 0; }

// Three users in one room that allows trading, each with an inventory of their own.
Scene set_up(const char* scammer, const char* victim, const char* other) {
    begin();
    fake_redis::hashes = {
        {"furni:30", fake_redis::chair_norja()},
        {"furni:31", fake_redis::with(fake_redis::chair_norja(), "item_name", "throne")},
        {"furni:1", fake_redis::post_it()},
        {"furni:32", fake_redis::with(fake_redis::chair_norja(), "item_name", "lamp")},
        {"furni:40", fake_redis::with(fake_redis::chair_norja(), "item_name", "CF_50")},
    };
    CHECK(login(SCAMMER, token_for(scammer)));
    CHECK(login(VICTIM, token_for(victim)));
    CHECK(login(OTHER, token_for(other)));
    fake::run_posted();
    fake_redis::answer_all(false);  // what logging in asked
    Scene s{g_hotel.users.find_by_username(scammer), g_hotel.users.find_by_username(victim), g_hotel.users.find_by_username(other)};
    if (!s.scammer || !s.victim || !s.other) return s;
    auto model = hotel::RoomModel::parse("trade_model", "1|0|2|0|x0x\r\n000\r\n000");
    hotel::cache_room_model(model);
    s.room = g_hotel.rooms.create(s.other->id, s.other->username(), "Market", "", "trade_model", 1, 25, 2);
    if (!s.room) return s;
    for (const int fd : {OTHER, SCAMMER, VICTIM}) {
        std::vector<uint8_t> enter = i32_body(s.room->id);
        put_str(enter, "");
        CHECK(hotel::on_message(g_hotel, fd, packet_with(in::ROOM_ENTER, enter)));
        CHECK(hotel::on_message(g_hotel, fd, request_packet(in::ROOM_ENTRY_DATA)));
    }
    fake::run_posted();
    CHECK(s.room->units.size() == 3);
    return s;
}

// Everyone out of the room, which ends their trades as leaving does.
void tear_down(Scene& s) {
    if (s.room) {
        hotel::eject_all(g_hotel, *s.room);
        g_hotel.rooms.remove(s.room->id);
    }
    CHECK(g_hotel.trades.empty());
    g_hotel.trades.clear();
    end({SCAMMER, VICTIM, OTHER});
}

// The way Nitro's window does it, for a start: both offer, accept, confirm, and the items change hands, each user's record to
// be saved with what they now have.
void honest_trade() {
    Scene s = set_up("ada", "ben", "cy");
    if (!s.ok()) return tear_down(s);
    const int32_t chair = s.scammer->inventory.items.add(CHAIR)->id;
    const int32_t throne = s.victim->inventory.items.add(THRONE)->id;
    s.open();
    CHECK(s.trade() != nullptr);
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(chair));
    send_from(VICTIM, in::TRADE_OFFER, i32_body(throne));
    CHECK(traded_count(s, 0) == 1 && traded_count(s, 1) == 1 && !has(s.scammer, chair) && !has(s.victim, throne));
    send_from(SCAMMER, in::TRADE_ACCEPT);
    send_from(VICTIM, in::TRADE_ACCEPT);
    send_from(SCAMMER, in::TRADE_CONFIRM);
    g_saved.clear();
    send_from(VICTIM, in::TRADE_CONFIRM);
    CHECK(!s.trade() && has(s.scammer, throne) && has(s.victim, chair) && !has(s.scammer, chair) && !has(s.victim, throne));
    // Both are saved with what they got: the item was out of both records while it was offered.
    CHECK(std::ranges::count(g_saved, s.scammer->id) > 0 && std::ranges::count(g_saved, s.victim->id) > 0);
    tear_down(s);
}

// The scam this was written for: the victim confirms; the scammer takes back their item, puts in junk, accepts and confirms. The
// victim's confirmation was for the old offer, and does not carry over: nothing changes hands until the victim accepts and
// confirms the new one.
void a_confirmation_is_for_what_was_accepted() {
    Scene s = set_up("dee", "eli", "fay");
    if (!s.ok()) return tear_down(s);
    const int32_t valuable = s.scammer->inventory.items.add(THRONE)->id;
    const int32_t junk = s.scammer->inventory.items.add(CHAIR)->id;
    const int32_t payment = s.victim->inventory.items.add(THRONE)->id;
    s.open();
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(valuable));
    send_from(VICTIM, in::TRADE_OFFER, i32_body(payment));
    send_from(SCAMMER, in::TRADE_ACCEPT);
    send_from(VICTIM, in::TRADE_ACCEPT);
    send_from(VICTIM, in::TRADE_CONFIRM);  // the victim agrees to the throne
    send_from(SCAMMER, in::TRADE_UNACCEPT);
    send_from(SCAMMER, in::TRADE_TAKE_BACK, i32_body(valuable));
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(junk));
    send_from(SCAMMER, in::TRADE_ACCEPT);
    send_from(SCAMMER, in::TRADE_CONFIRM);
    CHECK(s.trade() != nullptr && has(s.victim, payment) == false && traded_count(s, 1) == 1);
    CHECK(has(s.scammer, valuable) && !has(s.scammer, payment));
    CHECK(s.trade() && !s.trade()->sides[1].accepted && !s.trade()->sides[1].confirmed);
    // Nor does the victim's client confirming again, without accepting what is there now.
    send_from(VICTIM, in::TRADE_CONFIRM);
    CHECK(s.trade() != nullptr && !has(s.scammer, payment));
    // Once the victim has seen it and agreed to it, it goes through: the junk for the payment.
    send_from(VICTIM, in::TRADE_ACCEPT);
    send_from(VICTIM, in::TRADE_CONFIRM);
    CHECK(s.trade() != nullptr);  // the scammer's confirmation, too, was for before
    send_from(SCAMMER, in::TRADE_CONFIRM);
    CHECK(!s.trade() && has(s.scammer, payment) && has(s.victim, junk) && has(s.scammer, valuable) && !has(s.victim, valuable));
    tear_down(s);
}

// Offering more while the victim confirms (a delayed offer, or one sent on purpose after the victim accepted): accepting and
// confirming start over for both.
void an_offer_takes_back_both_confirmations() {
    Scene s = set_up("gus", "hal", "ivy");
    if (!s.ok()) return tear_down(s);
    const int32_t chair = s.scammer->inventory.items.add(CHAIR)->id;
    const int32_t extra = s.scammer->inventory.items.add(CHAIR)->id;
    const int32_t lamp = s.scammer->inventory.items.add(LAMP)->id;
    const int32_t throne = s.victim->inventory.items.add(THRONE)->id;
    s.open();
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(chair));
    send_from(VICTIM, in::TRADE_OFFER, i32_body(throne));
    send_from(SCAMMER, in::TRADE_ACCEPT);
    send_from(VICTIM, in::TRADE_ACCEPT);
    send_from(SCAMMER, in::TRADE_CONFIRM);
    send_from(VICTIM, in::TRADE_OFFER, i32_body(throne));  // already offered: out of the inventory, nothing happens
    CHECK(s.trade() && s.trade()->sides[0].confirmed);
    // The scammer's offer lands between the victim's accept and confirm: the victim's confirm is refused.
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(extra));
    CHECK(s.trade() && !s.trade()->sides[0].confirmed && !s.trade()->sides[0].accepted && !s.trade()->sides[1].accepted);
    send_from(VICTIM, in::TRADE_CONFIRM);
    CHECK(s.trade() != nullptr && has(s.scammer, extra) == false && !has(s.scammer, throne));
    // An offer still waiting for its item's definition, too: Redis answers after both accepted, and the victim's confirm comes
    // after that.
    send_from(SCAMMER, in::TRADE_TAKE_BACK, i32_body(extra));
    CHECK(has(s.scammer, extra) && traded_count(s, 0) == 1);
    send_only(SCAMMER, in::TRADE_OFFER, i32_body(lamp));
    CHECK(fake_redis::queries.size() == 1 && has(s.scammer, lamp));
    send_only(SCAMMER, in::TRADE_ACCEPT);
    send_only(VICTIM, in::TRADE_ACCEPT);
    send_only(SCAMMER, in::TRADE_CONFIRM);
    fake_redis::answer_all();
    CHECK(s.trade() && traded_count(s, 0) == 2 && !has(s.scammer, lamp));
    CHECK(s.trade() && !s.trade()->sides[0].accepted && !s.trade()->sides[1].accepted && !s.trade()->sides[0].confirmed);
    send_from(VICTIM, in::TRADE_CONFIRM);
    CHECK(s.trade() != nullptr && !has(s.scammer, throne));
    tear_down(s);
    CHECK(has(s.scammer, chair) && has(s.scammer, extra) && has(s.scammer, lamp) && has(s.victim, throne));  // all back
}

// Confirming without both having accepted: a client that skips the accept step gets nowhere.
void confirming_needs_both_accepted() {
    Scene s = set_up("jo", "kit", "lou");
    if (!s.ok()) return tear_down(s);
    const int32_t chair = s.scammer->inventory.items.add(CHAIR)->id;
    const int32_t throne = s.victim->inventory.items.add(THRONE)->id;
    s.open();
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(chair));
    send_from(VICTIM, in::TRADE_OFFER, i32_body(throne));
    send_from(SCAMMER, in::TRADE_ACCEPT);
    send_from(SCAMMER, in::TRADE_CONFIRM);
    send_from(VICTIM, in::TRADE_CONFIRM);
    CHECK(s.trade() && !s.trade()->sides[0].confirmed && !s.trade()->sides[1].confirmed && has(s.victim, throne) == false);
    // Accepting and taking it back right away, around the scammer's confirm.
    send_from(VICTIM, in::TRADE_ACCEPT);
    send_from(VICTIM, in::TRADE_UNACCEPT);
    send_from(SCAMMER, in::TRADE_CONFIRM);
    send_from(VICTIM, in::TRADE_CONFIRM);
    CHECK(s.trade() != nullptr && !has(s.scammer, throne));
    tear_down(s);
}

// Items that are not the user's, not tradeable, offered twice, or taken back once accepted.
void what_may_be_offered() {
    Scene s = set_up("max", "ned", "oz");
    if (!s.ok()) return tear_down(s);
    const int32_t chair = s.scammer->inventory.items.add(CHAIR)->id;
    const int32_t note = s.scammer->inventory.items.add(NOTE)->id;
    const int32_t theirs = s.victim->inventory.items.add(THRONE)->id;
    const int32_t bystander = s.other->inventory.items.add(THRONE)->id;
    s.open();
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(theirs));      // the victim's
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(bystander));   // someone else's
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(note));        // not tradeable
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(-999999));     // no such item
    CHECK(traded_count(s, 0) == 0 && has(s.victim, theirs) && has(s.other, bystander) && has(s.scammer, note));
    send_from(SCAMMER, in::TRADE_OFFER_MANY, ids_body({chair, chair, chair}));  // once
    CHECK(traded_count(s, 0) == 1 && !has(s.scammer, chair));
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(-chair));  // its negated id: the same item, already offered
    CHECK(traded_count(s, 0) == 1);
    // None, or a negative count: nothing.
    send_from(SCAMMER, in::TRADE_OFFER_MANY, ids_body({}));
    std::vector<uint8_t> negative;
    put_i32(negative, -1);
    CHECK(hotel::on_message(g_hotel, VICTIM, packet_with(in::TRADE_OFFER_MANY, negative)));
    fake::run_posted();
    CHECK(traded_count(s, 0) == 1 && traded_count(s, 1) == 0);
    // The victim's item can not be taken back by the scammer, nor theirs once accepted.
    send_from(VICTIM, in::TRADE_OFFER, i32_body(theirs));
    send_from(SCAMMER, in::TRADE_TAKE_BACK, i32_body(theirs));
    CHECK(traded_count(s, 1) == 1 && !has(s.scammer, theirs) && !has(s.victim, theirs));
    send_from(SCAMMER, in::TRADE_ACCEPT);
    send_from(SCAMMER, in::TRADE_TAKE_BACK, i32_body(chair));
    CHECK(traded_count(s, 0) == 1 && !has(s.scammer, chair));
    // Cancelling gives each their own back, once.
    send_from(SCAMMER, in::TRADE_CANCEL);
    CHECK(!s.trade() && has(s.scammer, chair) && has(s.victim, theirs) && !has(s.scammer, theirs));
    CHECK(s.scammer->inventory.items.size() == 2 && s.victim->inventory.items.size() == 1);
    send_from(SCAMMER, in::TRADE_CANCEL);  // no trade: nothing comes back twice
    CHECK(s.scammer->inventory.items.size() == 2);
    // More ids than the packet holds: a broken packet, which closes the connection, and nothing offered.
    s.open();
    std::vector<uint8_t> lying;
    put_i32(lying, 3);
    put_i32(lying, chair);
    CHECK(!hotel::on_message(g_hotel, SCAMMER, packet_with(in::TRADE_OFFER_MANY, lying)));
    fake::run_posted();
    CHECK(traded_count(s, 0) == 0 && has(s.scammer, chair));
    tear_down(s);
}

// One trade at a time, and only with another user in the same room.
void one_trade_each() {
    Scene s = set_up("pam", "quin", "rex");
    if (!s.ok()) return tear_down(s);
    s.open();
    CHECK(g_hotel.trades.size() == 1);
    // A second, either way, even with the trading status gone from the units (it shows the trade, it does not make it).
    for (hotel::RoomUnit& u : s.room->units) u.statuses.clear();
    // Each attempt starts the cooldown: past it for each.
    const auto open = [&](int fd, hotel::User* from, int32_t unit) {
        from->last_trade_s = 0;
        send_from(fd, in::TRADE_OPEN, i32_body(unit));
    };
    open(SCAMMER, s.scammer, s.unit(s.other));
    open(OTHER, s.other, s.unit(s.victim));
    open(OTHER, s.other, s.unit(s.scammer));
    CHECK(g_hotel.trades.size() == 1);
    send_from(SCAMMER, in::TRADE_CANCEL);
    open(SCAMMER, s.scammer, s.unit(s.scammer));  // with themselves
    open(SCAMMER, s.scammer, -5);
    open(SCAMMER, s.scammer, 9999);  // no such unit
    CHECK(g_hotel.trades.empty());
    // A user who has left the room cannot be traded with by their old unit.
    const int32_t gone = s.unit(s.victim);
    hotel::leave_room(g_hotel, *s.victim, false);
    open(SCAMMER, s.scammer, gone);
    CHECK(g_hotel.trades.empty());
    tear_down(s);
}

// Nothing is lost when the receiving inventory is full: the trade fails and both keep what they had; and the owner gets their
// items back even if their inventory filled up while they were offered.
void nothing_is_lost() {
    Scene s = set_up("sal", "tom", "uma");
    if (!s.ok()) return tear_down(s);
    const int32_t chair = s.scammer->inventory.items.add(CHAIR)->id;
    while (s.victim->inventory.items.add(THRONE)) {}  // full
    const int32_t throne = s.victim->inventory.items.items().front().id;
    s.open();
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(chair));
    send_from(VICTIM, in::TRADE_OFFER, i32_body(throne));  // a slot free, for one coming in
    while (s.victim->inventory.items.add(THRONE)) {}       // filled again while the trade is open
    for (const int fd : {SCAMMER, VICTIM}) send_from(fd, in::TRADE_ACCEPT);
    for (const int fd : {SCAMMER, VICTIM}) send_from(fd, in::TRADE_CONFIRM);
    CHECK(!s.trade() && sent_with(VICTIM, out::TRADE_CLOSED) != nullptr);
    CHECK(has(s.scammer, chair) && !has(s.victim, chair) && has(s.victim, throne) && !has(s.scammer, throne));
    CHECK(s.victim->inventory.items.size() == core::MAX_INVENTORY_ITEMS + 1);  // their own back, past the limit
    // The trading status is off both, so they can trade again.
    for (const hotel::RoomUnit& u : s.room->units)
        CHECK(std::ranges::none_of(u.statuses, [](const auto& st) { return st.first == "trd"; }));
    s.open();
    CHECK(s.trade() != nullptr);
    tear_down(s);
}

// Leaving, logging out, or the hotel stopping in the middle of a trade.
void leaving_and_stopping() {
    Scene s = set_up("val", "wes", "xia");
    if (!s.ok()) return tear_down(s);
    const int32_t chair = s.scammer->inventory.items.add(CHAIR)->id;
    const int32_t throne = s.victim->inventory.items.add(THRONE)->id;
    s.open();
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(chair));
    send_from(VICTIM, in::TRADE_OFFER, i32_body(throne));
    // What a user offers is saved with them: loaded again (the hotel stopped first), they have it.
    hotel::User loaded;
    CHECK(hotel::persist::user_from_json(g_hotel, hotel::persist::user_to_json(g_hotel, *s.scammer), loaded));
    CHECK(loaded.inventory.items.find(chair) != nullptr && loaded.inventory.items.find(throne) == nullptr);
    // The victim logs out: the trade ends, each with their own.
    hotel::on_closed(g_hotel, VICTIM);
    fake::run_posted();
    CHECK(!s.trade() && has(s.scammer, chair) && has(s.victim, throne) && !has(s.scammer, throne));
    tear_down(s);
}

// Credit furniture is cashed in for whoever gets it, and only them.
void credit_furniture() {
    Scene s = set_up("yan", "zed", "abe");
    if (!s.ok()) return tear_down(s);
    const int32_t coins = s.scammer->inventory.items.add(COINS)->id;
    const int32_t before = s.victim->credits(), mine = s.scammer->credits();
    s.open();
    send_from(SCAMMER, in::TRADE_OFFER, i32_body(coins));
    for (const int fd : {SCAMMER, VICTIM}) send_from(fd, in::TRADE_ACCEPT);
    for (const int fd : {SCAMMER, VICTIM}) send_from(fd, in::TRADE_CONFIRM);
    CHECK(!s.trade() && s.victim->credits() == before + 50 && s.scammer->credits() == mine);
    CHECK(!has(s.scammer, coins) && !has(s.victim, coins));
    tear_down(s);
}

// A room's owner lends rights, lets a user furnish the room, then deletes it: the user's furniture, and their disk in the jukebox, go
// back to them, and the owner's back to the owner, even past a full inventory.
void a_deleted_room_gives_everything_back() {
    Scene s = set_up("pia", "quin", "rae");  // rae owns the room
    if (!s.ok()) return tear_down(s);
    s.room->rights.push_back(s.victim->id);
    const int32_t chair = s.victim->inventory.items.add(CHAIR)->id;
    const int32_t lamp = s.other->inventory.items.add(LAMP)->id;
    const auto place = [](int fd, int32_t id, const char* where) {
        std::vector<uint8_t> b;
        put_str(b, std::to_string(id) + " " + where);
        send_from(fd, in::PLACE_ITEM, b);
    };
    place(VICTIM, chair, "0 2 0");
    place(OTHER, lamp, "2 2 0");
    CHECK(!has(s.victim, chair) && !has(s.other, lamp) && s.room->items.size() == 2);
    const int32_t disk = s.victim->inventory.items.add(CHAIR)->id;  // as if a disk: what matters is whose it is
    s.victim->inventory.items.remove(disk);
    s.room->trax.disks.push_back({.id = disk, .owner_id = s.victim->id, .definition_id = CHAIR, .extradata = "0"});
    while (!s.other->inventory.items.full()) s.other->inventory.items.add(NOTE);

    send_from(OTHER, in::DELETE_ROOM, i32_body(s.room->id));
    CHECK(g_hotel.rooms.all().empty());
    CHECK(has(s.victim, chair) && has(s.victim, disk));
    CHECK(has(s.other, lamp) && s.other->inventory.items.size() == core::MAX_INVENTORY_ITEMS + 1);
    s.room = nullptr;
    tear_down(s);
}

// The sticky pole's save names an item: only a sticky is written. Any other item of theirs kept its state, so a gift's contents, or
// a teleport's pair, could be written into it, and it was handed to the room's owner.
void a_sticky_pole_writes_only_stickies() {
    Scene s = set_up("sal", "tom", "uma");
    if (!s.ok()) return tear_down(s);
    s.room->rights.push_back(s.scammer->id);
    const int32_t chair = s.scammer->inventory.items.add(CHAIR)->id;
    std::vector<uint8_t> place;
    put_str(place, std::to_string(chair) + " 0 2 0");
    send_from(SCAMMER, in::PLACE_ITEM, place);
    CHECK(s.room->items.size() == 1);
    if (s.room->items.empty()) return tear_down(s);
    const std::string before = s.room->items[0].extradata;
    std::vector<uint8_t> save = i32_body(chair);
    put_str(save, ":w=1,1 l=0,0");
    put_str(save, "9CCEFF");
    put_str(save, R"({"items":[{"id":999,"definition":31}]})");
    send_from(SCAMMER, in::POSTIT_STICKY_POLE_SAVE, save);
    CHECK(s.room->items[0].extradata == before && s.room->items[0].owner_id == s.scammer->id);
    tear_down(s);
}

}  // namespace

int main() {
    g_hotel.events.listen<hotel::UserChanged>([](hotel::Hotel&, const hotel::UserChanged& e) {
        if (e.what & hotel::changed::SAVED) g_saved.push_back(e.user.id);
    });
    return run_tests({
        {"honest_trade", honest_trade},
        {"a_confirmation_is_for_what_was_accepted", a_confirmation_is_for_what_was_accepted},
        {"an_offer_takes_back_both_confirmations", an_offer_takes_back_both_confirmations},
        {"confirming_needs_both_accepted", confirming_needs_both_accepted},
        {"what_may_be_offered", what_may_be_offered},
        {"one_trade_each", one_trade_each},
        {"nothing_is_lost", nothing_is_lost},
        {"leaving_and_stopping", leaving_and_stopping},
        {"credit_furniture", credit_furniture},
        {"a_deleted_room_gives_everything_back", a_deleted_room_gives_everything_back},
        {"a_sticky_pole_writes_only_stickies", a_sticky_pole_writes_only_stickies},
    });
}
