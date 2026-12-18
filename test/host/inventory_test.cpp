// host_test: link hotel_core, own redis
// Host tests for the furniture inventory: ItemsComponent (hotel/inventory/items.hpp), InventoryItemsComposer and the rest of
// hotel/users/furniture.hpp, with the definitions from fake_redis.hpp's Redis; and the badges (hotel/users/badges.hpp). Run
// with scripts/host_test.sh.
#include <cstdio>
#include <string>
#include <vector>

#include "fake_redis.hpp"
#include "helpers.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/users/furniture.hpp"
#include "hotel/inventory/items.hpp"
#include "hotel/users/users.hpp"

using hotel::inventory::Item;

namespace {

// The packet as the client gets it.
std::vector<uint8_t> composed(const hotel::Composer& c) {
    hotel::Writer m = hotel::Writer::measuring();
    c.compose(m);
    std::vector<uint8_t> b(m.size());
    hotel::Writer w{b};
    CHECK(c.compose(w));
    return b;
}

hotel::items::Definition definition(int32_t id, const fake_redis::Hash& row) {
    return hotel::items::ItemDefinition::parse(id, fake_redis::definition_reply(row));
}

struct ReadItem {
    int32_t id = 0;
    std::string type;
    int32_t sprite = 0, category = 0, flags = 0;
    std::string extradata;
    int32_t limited_number = 0, limited_stack = 0;
    bool recycle = false, trade = false, stack = false, marketplace = false;
    bool floor_tail = false;
    int32_t floor_value = 0;
};

// One item of InventoryItems, as Nitro's FurnitureListItemParser reads it.
ReadItem read_item(BodyReader& r) {
    ReadItem i;
    i.id = r.i32();
    i.type = r.str();
    CHECK(r.i32() == i.id);
    i.sprite = r.i32();
    i.category = r.i32();
    i.flags = r.i32();
    i.extradata = r.str();
    if (i.flags & 256) i.limited_number = r.i32(), i.limited_stack = r.i32();
    i.recycle = r.boolean(), i.trade = r.boolean(), i.stack = r.boolean(), i.marketplace = r.boolean();
    CHECK(r.i32() == -1 && r.boolean() && r.i32() == -1);
    if (i.type == "S") {
        CHECK(r.str().empty());
        i.floor_tail = true;
        i.floor_value = r.i32();
    }
    return i;
}

void items_component() {
    hotel::User u;
    auto& items = u.inventory.items;
    const Item* a = items.add(30);
    CHECK(a && a->definition_id == 30 && a->extradata == "0" && !a->limited());
    const int32_t first = a->id;
    const Item* b = items.add(1, std::string(hotel::inventory::ItemsComponent::MAX_EXTRADATA + 100, 'x'), 7, 50);
    CHECK(b && b->id == first + 1 && b->extradata.size() == hotel::inventory::ItemsComponent::MAX_EXTRADATA);  // cut
    CHECK(b && b->limited() && b->limited_number == 7 && b->limited_stack == 50);
    CHECK(items.find(first) && items.find(first)->definition_id == 30 && !items.find(first + 99));
    CHECK(items.remove(first) && !items.remove(first) && items.size() == 1);
    while (!items.full()) CHECK(items.add(2));
    CHECK(items.size() == core::MAX_INVENTORY_ITEMS && !items.add(2));

    // A restored item keeps its id, and later items come after it.
    hotel::User v;
    CHECK(v.inventory.items.restore({first + 1000, 3, ""}));
    CHECK(!v.inventory.items.restore({first + 1000, 4, "x"}));  // the id is taken
    CHECK(v.inventory.items.items()[0].extradata == "0");
    const Item* c = v.inventory.items.add(5);
    CHECK(c && c->id == first + 1001);
}

void composer_writes_as_arcturus() {
    const auto chair = definition(30, fake_redis::chair_norja());
    const auto note = definition(1, fake_redis::post_it());
    const auto poster = definition(4001, fake_redis::with(fake_redis::post_it(), "item_name", "poster"));
    const auto disk = definition(4002, fake_redis::with(fake_redis::chair_norja(), "item_name", "song_disk"));
    CHECK(chair && note && poster && disk);
    if (!chair || !note || !poster || !disk) return;
    const Item items[] = {{11, 30, "0"}, {12, 1, "FFFF33"}, {13, 4001, "1003"}, {14, 30, "1", 3, 100}, {15, 4002, "Song\nby me\n27"}};
    const hotel::InventoryEntry entries[] = {{&items[0], chair.get()}, {&items[1], note.get()}, {&items[2], poster.get()},
                                             {&items[3], chair.get()}, {&items[4], disk.get()}};
    const std::vector<uint8_t> p = composed(hotel::InventoryItemsComposer{2, 1, entries});
    BodyReader r{p};
    CHECK(r.i32() == 2 && r.i32() == 1 && r.i32() == 5);
    const ReadItem c = read_item(r);
    CHECK(c.id == 11 && c.type == "S" && c.sprite == 30 && c.category == 1 && c.flags == 0 && c.extradata == "0");
    CHECK(!c.recycle && c.trade && c.stack && !c.marketplace && c.floor_tail && c.floor_value == 1);
    const ReadItem n = read_item(r);  // a wall item: no floor fields at the end
    CHECK(n.id == 12 && n.type == "I" && n.sprite == 1 && n.category == 1 && n.extradata == "FFFF33" && !n.floor_tail);
    CHECK(!n.trade && n.stack && n.marketplace);
    const ReadItem po = read_item(r);  // a poster: category 6, then 0 and its state
    CHECK(po.id == 13 && po.category == 6 && po.flags == 0 && po.extradata == "1003");
    const ReadItem l = read_item(r);  // a limited edition: flag 256, its number and stack, and it does not stack in the inventory
    CHECK(l.id == 14 && l.flags == 256 && l.extradata == "1" && l.limited_number == 3 && l.limited_stack == 100 && !l.stack);
    const ReadItem d = read_item(r);  // a song disk: category 8, and its song's id at the end
    CHECK(d.id == 15 && d.category == 8 && d.floor_value == 27);
    CHECK(r.at_end());
}

void fragments() {
    using hotel::fragment_starts;
    CHECK(fragment_starts({}, 100, 10) == std::vector<size_t>{0});
    const std::vector<size_t> sizes = {40, 40, 40, 150, 10, 10, 10};
    // 40 + 40 fit 100; the third would not. 150 is over on its own, so it is a fragment of one.
    CHECK(fragment_starts(sizes, 100, 10) == (std::vector<size_t>{0, 2, 3, 4}));
    CHECK(fragment_starts(sizes, 1000, 3) == (std::vector<size_t>{0, 3, 6}));
}

// InventoryItems sent to conn, as (total, fragment, items).
struct Sent {
    int32_t total = 0, fragment = 0;
    std::vector<ReadItem> items;
};
std::vector<Sent> inventory_sent_to(int conn) {
    std::vector<Sent> out;
    for (const fake::Sent& s : fake::sent) {
        if (s.conn != conn || header_of(s) != out::INVENTORY_ITEMS) continue;
        BodyReader r{s.bytes};
        Sent x{r.i32(), r.i32(), {}};
        const int32_t n = r.i32();
        for (int32_t i = 0; i < n && r.ok; i++) x.items.push_back(read_item(r));
        CHECK(r.at_end());
        out.push_back(x);
    }
    return out;
}

void request_inventory() {
    begin();
    fake_redis::hashes = {{"furni:30", fake_redis::chair_norja()}, {"furni:1", fake_redis::post_it()}};
    CHECK(login(1, token_for("Alice")));
    fake_redis::answer_all(false);  // what logging in asked
    hotel::User* alice = g_hotel.users.find_by_username("Alice");
    if (!alice) return;
    fake::sent.clear();

    // Nothing in the inventory: no Redis, and fragment -1 of 1, as Arcturus.
    CHECK(hotel::on_message(g_hotel, 1, request_packet(hotel::packets::in::REQUEST_INVENTORY_ITEMS)));
    fake::run_posted();
    auto sent = inventory_sent_to(1);
    CHECK(fake_redis::queries.empty() && sent.size() == 1 && sent[0].total == 1 && sent[0].fragment == -1 && sent[0].items.empty());

    const int32_t chair = alice->inventory.items.add(30)->id;
    const int32_t chair2 = alice->inventory.items.add(30)->id;
    const int32_t note = alice->inventory.items.add(1, "FFFF33")->id;
    alice->inventory.items.add(77);  // no such definition
    fake::sent.clear();
    fake::now_us += 500'000;  // past the packet's limit (Router::limit)
    CHECK(hotel::on_message(g_hotel, 1, request_packet(hotel::packets::in::REQUEST_INVENTORY_ITEMS)));
    CHECK(fake_redis::queries.size() == 1 && fake_redis::queries.front().commands.size() == 3);  // each definition once
    fake_redis::answer();
    sent = inventory_sent_to(1);
    CHECK(sent.size() == 1 && sent[0].total == 1 && sent[0].fragment == 0 && sent[0].items.size() == 3);
    if (sent.size() == 1 && sent[0].items.size() == 3) {
        CHECK(sent[0].items[0].id == chair && sent[0].items[0].sprite == 30 && sent[0].items[1].id == chair2);
        CHECK(sent[0].items[2].id == note && sent[0].items[2].type == "I" && sent[0].items[2].extradata == "FFFF33");
    }

    // Redis down, nothing cached: the inventory goes out empty.
    fake::sent.clear();
    fake::now_us += 500'000;  // past the packet's limit (Router::limit)
    CHECK(hotel::on_message(g_hotel, 1, request_packet(hotel::packets::in::REQUEST_INVENTORY_ITEMS)));
    fake_redis::answer(false);
    sent = inventory_sent_to(1);
    CHECK(sent.size() == 1 && sent[0].items.empty());

    // Asked again within half a second (Arcturus's RequestInventoryItemsEvent.getRatelimit): dropped, nothing asked or sent.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 1, request_packet(hotel::packets::in::REQUEST_INVENTORY_ITEMS)));
    fake::run_posted();
    CHECK(fake_redis::queries.empty() && inventory_sent_to(1).empty());

    // Gone before Redis answers: nothing is sent.
    fake::sent.clear();
    fake::now_us += 500'000;  // past the packet's limit (Router::limit)
    CHECK(hotel::on_message(g_hotel, 1, request_packet(hotel::packets::in::REQUEST_INVENTORY_ITEMS)));
    hotel::on_closed(g_hotel, 1);
    fake::run_posted();
    fake_redis::answer();
    CHECK(inventory_sent_to(1).empty());
    fake_redis::hashes.clear();
}

void new_items_are_announced() {
    begin();
    CHECK(login(2, token_for("Bob")));
    fake_redis::answer_all(false);
    hotel::User* bob = g_hotel.users.find_by_username("Bob");
    if (!bob) return;
    fake::sent.clear();
    const int32_t ids[] = {41, 42};
    hotel::notify_new_items(*bob, ids);
    fake::run_posted();
    CHECK(headers_sent_to(2) == (std::vector<uint16_t>{out::ADD_HABBO_ITEM, out::INVENTORY_REFRESH}));
    if (!fake::sent.empty()) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 1 && r.i32() == 1 && r.i32() == 2 && r.i32() == 41 && r.i32() == 42 && r.at_end());
    }
    end({2});
}

std::vector<std::string> codes(const std::vector<const hotel::inventory::Badge*>& badges) {
    std::vector<std::string> out;
    for (const hotel::inventory::Badge* b : badges) out.push_back(b->code);
    return out;
}

// The badges: wearing them as Arcturus's UserWearBadgeEvent, showing them, and a rank's badge taken at login from those without it.
void badges() {
    begin();
    CHECK(login(1, token_for("Alice")));
    fake_redis::answer_all(false);
    hotel::User* alice = g_hotel.users.find_by_username("Alice");
    if (!alice) return;
    hotel::inventory::BadgesComponent& badges = alice->inventory.badges;
    const int32_t hc = badges.add("HC1").id;
    const int32_t login1 = badges.add("ACH_Login1").id;
    badges.add("ADM");

    // A code in any case; skipped: an unknown badge, one given a slot already, a slot taken already, a slot past 5.
    using Slots = std::vector<std::pair<int32_t, std::string>>;
    const Slots slots = {{2, "hc1"}, {1, "ACH_Login1"}, {3, "NOPE"}, {4, "HC1"}, {1, "ADM"}, {6, "ADM"}, {0, "ADM"}};
    CHECK(codes(badges.wear(slots)) == (std::vector<std::string>{"HC1", "ACH_Login1"}));
    CHECK(codes(badges.worn()) == (std::vector<std::string>{"ACH_Login1", "HC1"}));  // by slot
    CHECK(codes(badges.wear(Slots{{5, "ADM"}})) == std::vector<std::string>{"ADM"});  // the others taken off
    CHECK(codes(badges.worn()) == std::vector<std::string>{"ADM"});

    // As Nitro sends it, only the slots filled; out of a room, UserBadges to the user alone.
    fake::sent.clear();
    std::vector<uint8_t> body;
    put_i32(body, 1);
    put_str(body, "HC1");
    put_i32(body, 2);
    put_str(body, "ACH_Login1");
    CHECK(hotel::on_message(g_hotel, 1, packet_with(hotel::packets::in::WEAR_BADGES, body)));
    fake::run_posted();
    CHECK(headers_sent_to(1) == std::vector<uint16_t>{out::USER_BADGES});
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == int32_t(alice->id) && r.i32() == 2 && r.i32() == 1 && r.str() == "HC1" && r.i32() == 2 &&
              r.str() == "ACH_Login1" && r.at_end());
    }
    body.resize(body.size() - 1);  // cut off: not read
    fake::now_us += core::US_PER_S;  // past the packet's limit (Router::limit), which would drop it unread
    CHECK(!hotel::on_message(g_hotel, 1, packet_with(hotel::packets::in::WEAR_BADGES, body)));
    CHECK(codes(badges.worn()) == (std::vector<std::string>{"HC1", "ACH_Login1"}));
    CHECK(login(1, token_for("Alice")));  // disconnected for that
    fake_redis::answer_all(false);

    // The inventory: every badge, then those worn by slot.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 1, request_packet(hotel::packets::in::REQUEST_BADGES)));
    fake::run_posted();
    CHECK(headers_sent_to(1) == std::vector<uint16_t>{out::INVENTORY_BADGES});
    if (fake::sent.size() == 1) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 3 && r.i32() == hc && r.str() == "HC1" && r.i32() == login1 && r.str() == "ACH_Login1" && r.i32() > 0 &&
              r.str() == "ADM");
        CHECK(r.i32() == 2 && r.i32() == 1 && r.str() == "HC1" && r.i32() == 2 && r.str() == "ACH_Login1" && r.at_end());
    }

    // Someone's worn badges; none for nobody.
    const auto wearing = [](int32_t user_id) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, 1, packet_with(hotel::packets::in::REQUEST_WEARING_BADGES, i32_body(user_id))));
        fake::run_posted();
        std::vector<std::string> out;
        if (fake::sent.size() != 1 || header_of(fake::sent[0]) != hotel::packets::out::USER_BADGES) return out;
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == user_id);
        for (int32_t n = r.i32(); n > 0 && r.ok; n--) {
            r.i32();
            out.push_back(r.str());
        }
        CHECK(r.at_end());
        return out;
    };
    CHECK(wearing(int32_t(alice->id)) == (std::vector<std::string>{"HC1", "ACH_Login1"}));
    CHECK(wearing(999999).empty());

    // Logging in without the Administrator's rank takes ADM, and only that.
    CHECK(alice->inventory.badges.find("ADM") != nullptr);
    hotel::on_closed(g_hotel, 1);
    fake::run_posted();
    CHECK(login(1, token_for("Alice")));
    fake_redis::answer_all(false);
    CHECK(!alice->inventory.badges.find("ADM") && alice->inventory.badges.find("HC1") && alice->inventory.badges.find("ACH_Login1"));
    end({1});
}

}  // namespace

int main() {
    return run_tests({{"items_component", items_component},
                      {"composer_writes_as_arcturus", composer_writes_as_arcturus},
                      {"fragments", fragments},
                      {"request_inventory", request_inventory},
                      {"new_items_are_announced", new_items_are_announced},
                      {"badges", badges}});
}
