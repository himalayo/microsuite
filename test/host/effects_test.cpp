// host_test: link hotel_core
// Host tests for avatar effects: UserEffectComponent (hotel/inventory/effects.hpp), UserEffectsListComposer, and wearing them
// (hotel/users/effects.hpp): activating, choosing, in a room, coming off. Run with scripts/host_test.sh.
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

#include "helpers.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/inventory/effects.hpp"

using hotel::inventory::UserEffect;
using hotel::inventory::UserEffectComponent;

namespace {

namespace in = hotel::packets::in;

int64_t now_s() { return int64_t(fake::now_us / core::US_PER_S); }

// ---- UserEffectComponent ----

void create_effect() {
    hotel::User u;  // offline: kept, nothing sent
    UserEffectComponent& c = u.inventory.effects;
    c.create_effect(7);
    const UserEffect* e = c.find(7);
    CHECK(e && e->duration == 86400 && e->total == 1 && !e->activated() && !e->permanent());
    c.create_effect(7, 999);  // one more, the first duration kept
    CHECK(c.effects().size() == 1 && c.find(7)->total == 2 && c.find(7)->duration == 86400);
    for (int i = 0; i < 150; i++) c.create_effect(7);
    CHECK(c.find(7)->total == UserEffectComponent::MAX_TOTAL);
    for (int id : {5, 3, 5}) c.create_effect(id, 0);
    CHECK(c.effects().size() == 3 && c.effects()[1].effect == 5 && c.effects()[2].effect == 3 && c.find(3)->permanent());
    CHECK(!c.find(1));
}

void activating() {
    hotel::User u;
    UserEffectComponent& c = u.inventory.effects;
    c.restore({.effect = 4, .duration = 600, .total = 2});
    c.restore({.effect = 9, .duration = 0});
    c.restore({.effect = 4, .duration = 1});  // one per id: the first kept
    CHECK(c.effects().size() == 2 && c.find(4)->duration == 600);
    CHECK(!c.activate(1, 100));  // not the user's

    CHECK(c.activate(4, 100) && c.find(4)->activated_s == 100 && c.find(4)->total == 2);
    CHECK(UserEffectComponent::seconds_left(*c.find(4), 100) == 600);
    CHECK(UserEffectComponent::seconds_left(*c.find(4), 400) == 300);  // counting down, unlike Arcturus's
    CHECK(c.activate(4, 400) && c.find(4)->activated_s == 100);       // the one in use goes on
    // Run out: one fewer, and the next starts.
    CHECK(c.activate(4, 700) && c.find(4)->activated_s == 700 && c.find(4)->total == 1);
    CHECK(UserEffectComponent::seconds_left(*c.find(4), 2000) == 0);
    CHECK(!c.activate(4, 1300) && !c.find(4)->activated() && c.find(4)->total == 0);  // the last one ran out

    CHECK(c.activate(9, 100) && !c.find(9)->activated());  // permanent: nothing to start
    CHECK(UserEffectComponent::seconds_left(*c.find(9), 100) == std::numeric_limits<int32_t>::max());
    CHECK(UserEffectComponent::seconds_left(UserEffect{.effect = 2, .duration = 50}, 100) == 50);  // not started: all of it
}

// ---- UserEffectsListComposer ----

struct Entry {
    int32_t effect, type, duration, inactive, remaining;
    bool permanent;
};

std::vector<Entry> composed(std::span<const UserEffect> effects) {
    hotel::Writer m = hotel::Writer::measuring();
    hotel::UserEffectsListComposer{effects}.compose(m);
    std::vector<uint8_t> b(m.size());
    hotel::Writer w{b};
    CHECK(hotel::UserEffectsListComposer{effects}.compose(w));
    BodyReader r{b};
    std::vector<Entry> out;
    for (int32_t n = r.i32(); n > 0 && r.ok; n--) {
        Entry e{};
        e.effect = r.i32();
        e.type = r.i32();
        e.duration = r.i32();
        e.inactive = r.i32();
        e.remaining = r.i32();
        e.permanent = r.boolean();
        out.push_back(e);
    }
    CHECK(r.at_end());
    return out;
}

void composer_writes_each_kind_of_effect() {
    const int64_t now = now_s();
    const std::vector<UserEffect> effects{
        {.effect = 1, .duration = 0},                                           // permanent
        {.effect = 2, .duration = 600, .total = 3},                             // timed, none in use
        {.effect = 3, .duration = 600, .activated_s = now - 100, .total = 3},  // timed, one in use for 100 s
    };
    const std::vector<Entry> e = composed(effects);
    CHECK(e.size() == 3);
    if (e.size() != 3) return;
    CHECK(e[0].effect == 1 && e[0].type == 0 && e[0].duration == std::numeric_limits<int32_t>::max() && e[0].inactive == 0 &&
          e[0].remaining == 0 && e[0].permanent);
    CHECK(e[1].effect == 2 && e[1].duration == 600 && e[1].inactive == 3 && e[1].remaining == 0 && !e[1].permanent);
    CHECK(e[2].effect == 3 && e[2].inactive == 2 && e[2].remaining == 500 && !e[2].permanent);
    CHECK(composed({}).empty());
}

// ---- wearing them ----

void wearing() {
    begin();
    CHECK(login(60, token_for("gina")));
    CHECK(login(61, token_for("hank")));
    fake::run_posted();
    hotel::User* gina = g_hotel.users.find_by_username("gina");
    hotel::User* hank = g_hotel.users.find_by_username("hank");
    CHECK(gina && hank);
    if (!gina || !hank) return end({60, 61});
    const auto send_from = [](int fd, uint16_t header, const std::vector<uint8_t>& body) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
        fake::run_posted();
    };
    const auto effect_shown = [](int fd) {  // the ROOM_USER_EFFECTs fd got: unit, effect
        std::vector<std::pair<int32_t, int32_t>> out;
        for (const fake::Sent& s : fake::sent) {
            if (s.conn != fd || header_of(s) != out::ROOM_USER_EFFECT) continue;
            BodyReader r{s.bytes};
            const int32_t unit = r.i32(), effect = r.i32();
            CHECK(r.i32() == 0 && r.at_end());
            out.emplace_back(unit, effect);
        }
        return out;
    };
    gina->inventory.effects.restore({.effect = 4, .duration = 600, .total = 1});

    // Activating: nothing to say. With none left: gone from the list.
    send_from(60, in::ACTIVATE_EFFECT, i32_body(4));
    CHECK(fake::sent.empty() && gina->inventory.effects.find(4)->activated());
    send_from(60, in::ACTIVATE_EFFECT, i32_body(77));  // not hers
    CHECK(fake::sent.empty());

    // Chosen out of a room: told, and worn on entering one.
    send_from(60, in::ENABLE_EFFECT, i32_body(4));
    CHECK(headers_sent_to(60) == std::vector<uint16_t>{out::EFFECT_ACTIVATED});
    if (!fake::sent.empty()) {
        BodyReader r{fake::sent[0].bytes};
        CHECK(r.i32() == 4 && r.i32() == 600 && !r.boolean() && r.at_end());
    }
    CHECK(gina->inventory.effects.selected() == 4);

    auto model = hotel::RoomModel::parse("fx_model", "0|0|2|0|000\r\n000");
    CHECK(model != nullptr);
    if (!model) return end({60, 61});
    hotel::cache_room_model(model);
    hotel::Room* room = g_hotel.rooms.create(gina->id, gina->username(), "Gina's", "", "fx_model", 1, 25, 0);
    CHECK(room != nullptr);
    if (!room) return end({60, 61});
    gina->nux = true;
    const auto enter = [&](int fd) {
        std::vector<uint8_t> b = i32_body(room->id);
        put_str(b, "");
        send_from(fd, in::ROOM_ENTER, b);
        send_from(fd, in::FURNITURE_ALIASES, {});
    };
    enter(60);
    const hotel::RoomUnit* unit = room->unit_of(*gina);
    CHECK(unit && unit->effect == 4);
    if (!unit) return end({60, 61});
    const int32_t gina_unit = unit->id;
    // To the room, then again in what everyone is doing, as Arcturus.
    CHECK(effect_shown(60) == (std::vector<std::pair<int32_t, int32_t>>{{gina_unit, 4}, {gina_unit, 4}}));

    // A newcomer sees it, after their own.
    enter(61);
    const hotel::RoomUnit* hank_unit = room->unit_of(*hank);
    CHECK(hank_unit != nullptr);
    if (!hank_unit) return end({60, 61});
    CHECK(effect_shown(61) == (std::vector<std::pair<int32_t, int32_t>>{{hank_unit->id, 0}, {gina_unit, 4}}));

    // Choosing none: off, for the room.
    send_from(60, in::ENABLE_EFFECT, i32_body(0));
    CHECK(effect_shown(61) == (std::vector<std::pair<int32_t, int32_t>>{{gina_unit, 0}}));
    CHECK(gina->inventory.effects.selected() == 0 && fake::sent.size() == 2);  // nothing more to gina

    // Chosen in the room: on for its time left, then off when that is up.
    fake::now_us += 100 * core::US_PER_S;
    send_from(60, in::ENABLE_EFFECT, i32_body(4));
    CHECK(effect_shown(61) == (std::vector<std::pair<int32_t, int32_t>>{{gina_unit, 4}}));
    CHECK(headers_sent_to(60) == (std::vector<uint16_t>{out::ROOM_USER_EFFECT, out::EFFECT_ACTIVATED}));
    const auto tick = [] {
        fake::sent.clear();
        hotel::cycle_rooms(g_hotel);
        fake::run_posted();
    };
    fake::now_us += 499 * core::US_PER_S;
    tick();
    CHECK(effect_shown(61).empty());
    fake::now_us += 2 * core::US_PER_S;
    tick();
    CHECK(effect_shown(61) == (std::vector<std::pair<int32_t, int32_t>>{{gina_unit, 0}}));

    // Its last one run out: chosen again, it is gone instead.
    send_from(60, in::ENABLE_EFFECT, i32_body(4));
    CHECK(headers_sent_to(60) == std::vector<uint16_t>{out::EFFECTS_LIST_REMOVE});
    CHECK(effect_shown(61).empty() && gina->inventory.effects.find(4)->total == 0);
    end({60, 61});
}

}  // namespace

int main() {
    return run_tests({{"create_effect", create_effect},
                      {"activating", activating},
                      {"composer_writes_each_kind_of_effect", composer_writes_each_kind_of_effect},
                      {"wearing", wearing}});
}
