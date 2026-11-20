// Host tests for UserEffectComponent and UserEffectsListComposer. Run with scripts/host_test.sh.
//
// effects.cpp is not linked: notify() is defined below so the tests can see what the client would be told, and choose whether the
// user is online. User is only forward-declared by effects.hpp, so an empty one stands in for the real users.hpp.
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

#include "fake_platform.hpp"
#include "hotel/composers.hpp"
#include "hotel/inventory/effects.hpp"

namespace hotel {
struct User {};
}  // namespace hotel

using hotel::inventory::UserEffect;
using hotel::inventory::UserEffectComponent;

namespace {
std::vector<UserEffect> g_notified;  // every effect passed to notify(), in order
bool g_online = true;                // what notify() returns
int g_failures = 0;
}  // namespace

bool UserEffectComponent::notify(const UserEffect& effect) {
    g_notified.push_back(effect);
    return g_online;
}

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                 \
        }                                                                 \
    } while (0)

namespace {

void reset() {
    g_notified.clear();
    g_online = true;
    fake::now_us = 0;
}

// ---- UserEffectComponent ----

void create_effect_adds_with_default_duration() {
    hotel::User u;
    UserEffectComponent c(u);
    UserEffect* e = c.create_effect(7);
    CHECK(e != nullptr);
    CHECK(e->effect == 7);
    CHECK(e->duration == 86400);
    CHECK(e->total == 1);
    CHECK(!e->enabled);
    CHECK(e->activation_timestamp == -1);
    CHECK(c.effects().size() == 1);
    CHECK(&c.effects()[0] == e);
    CHECK(g_notified.size() == 1 && g_notified[0].effect == 7 && g_notified[0].duration == 86400);
}

void create_effect_with_duration() {
    hotel::User u;
    UserEffectComponent c(u);
    UserEffect* e = c.create_effect(4, 3600);
    CHECK(e->duration == 3600);
    CHECK(g_notified.size() == 1 && g_notified[0].duration == 3600);
}

void create_effect_again_adds_one_more() {
    hotel::User u;
    UserEffectComponent c(u);
    c.create_effect(7, 100);
    UserEffect* e = c.create_effect(7, 999);
    CHECK(c.effects().size() == 1);
    CHECK(e->total == 2);
    CHECK(e->duration == 100);  // the first duration is kept
    CHECK(g_notified.size() == 2);
    CHECK(g_notified[1].total == 2);
}

void create_effect_total_stops_at_100() {
    hotel::User u;
    UserEffectComponent c(u);
    for (int i = 0; i < 150; i++) c.create_effect(7);
    CHECK(c.effects().size() == 1);
    CHECK(c.find(7)->total == 100);
}

void find_missing_and_present() {
    hotel::User u;
    UserEffectComponent c(u);
    CHECK(c.find(1) == nullptr);
    c.create_effect(1);
    c.create_effect(2);
    CHECK(c.find(3) == nullptr);
    UserEffect* e = c.find(2);
    CHECK(e != nullptr && e->effect == 2);
    e->enabled = true;  // find gives the stored effect, not a copy
    CHECK(c.effects()[1].enabled);
}

void effects_keep_insertion_order_one_per_id() {
    hotel::User u;
    UserEffectComponent c(u);
    for (int id : {5, 3, 9, 3, 5, 1}) c.create_effect(id);
    auto all = c.effects();
    CHECK(all.size() == 4);
    if (all.size() == 4) {
        CHECK(all[0].effect == 5 && all[0].total == 2);
        CHECK(all[1].effect == 3 && all[1].total == 2);
        CHECK(all[2].effect == 9 && all[2].total == 1);
        CHECK(all[3].effect == 1 && all[3].total == 1);
    }
}

void create_effect_pointer_is_the_stored_effect_after_growth() {
    hotel::User u;
    UserEffectComponent c(u);
    for (int id = 0; id < 64; id++) {  // enough adds to make the vector reallocate several times
        UserEffect* e = c.create_effect(id);
        CHECK(e == c.find(id));
        CHECK(e->effect == id);
    }
    CHECK(c.effects().size() == 64);
    for (int id = 0; id < 64; id++) CHECK(c.find(id) && c.find(id)->effect == id);
}

void add_effect_copies_every_field() {
    hotel::User u;
    UserEffectComponent c(u);
    UserEffect in{.effect = 3, .duration = 50, .activation_timestamp = 1234, .total = 7, .enabled = true, .is_rank_enable = true};
    CHECK(c.add_effect(in));
    UserEffect* e = c.find(3);
    CHECK(e != nullptr);
    CHECK(e->duration == 50 && e->activation_timestamp == 1234 && e->total == 7 && e->enabled && e->is_rank_enable);
    CHECK(g_notified.size() == 1 && g_notified[0].effect == 3);
}

void add_effect_keeps_the_existing_one() {
    hotel::User u;
    UserEffectComponent c(u);
    c.create_effect(3, 100);
    c.add_effect(UserEffect{.effect = 3, .duration = 5, .total = 40});
    CHECK(c.effects().size() == 1);
    CHECK(c.find(3)->duration == 100);
    CHECK(c.find(3)->total == 1);
    CHECK(g_notified.size() == 2);  // the client is told again either way
}

void offline_user_keeps_the_effect() {
    hotel::User u;
    UserEffectComponent c(u);
    g_online = false;
    CHECK(!c.add_effect(UserEffect{.effect = 8}));
    CHECK(c.create_effect(9) != nullptr);
    CHECK(c.effects().size() == 2);
    CHECK(c.find(8) && c.find(9));
}

// ---- UserEffectsListComposer ----

std::vector<uint8_t> compose(std::span<const UserEffect> effects) {
    std::vector<uint8_t> buf(1024);
    hotel::Writer w(buf);
    CHECK(hotel::UserEffectsListComposer{effects}.compose(w));
    buf.resize(w.size());
    return buf;
}

struct Entry {
    int32_t effect, type, duration, inactive, remaining;
    bool permanent;
};

Entry read_entry(hotel::Reader& r) {
    Entry e{};
    e.effect = r.i32();
    e.type = r.i32();
    e.duration = r.i32();
    e.inactive = r.i32();
    e.remaining = r.i32();
    e.permanent = r.boolean();
    return e;
}

void composer_empty_list() {
    auto bytes = compose({});
    hotel::Reader r(bytes);
    CHECK(r.i32() == 6);  // header + count
    CHECK(r.i16() == hotel::packets::out::USER_EFFECTS_LIST);
    CHECK(r.i32() == 0);
    CHECK(r.ok() && bytes.size() == 10);
}

void composer_writes_each_kind_of_effect() {
    fake::now_us = 10'000'000'000;  // 10000 s since boot
    std::vector<UserEffect> effects{
        {.effect = 1, .duration = 0},                                                          // permanent
        {.effect = 2, .duration = 600, .total = 3, .enabled = false},                          // timed, not running
        {.effect = 3, .duration = 600, .activation_timestamp = 9900, .total = 3, .enabled = true},  // timed, running for 100 s
    };
    auto bytes = compose(effects);
    hotel::Reader r(bytes);
    CHECK(r.i32() == int32_t(bytes.size() - 4));
    CHECK(r.i16() == hotel::packets::out::USER_EFFECTS_LIST);
    CHECK(r.i32() == 3);

    Entry p = read_entry(r);
    CHECK(p.effect == 1 && p.type == 0);
    CHECK(p.duration == std::numeric_limits<int32_t>::max());
    CHECK(p.inactive == 0 && p.remaining == 0 && p.permanent);

    Entry idle = read_entry(r);
    CHECK(idle.effect == 2 && idle.duration == 600);
    CHECK(idle.inactive == 3);  // none in use
    CHECK(idle.remaining == 0 && !idle.permanent);

    Entry on = read_entry(r);
    CHECK(on.effect == 3 && on.duration == 600);
    CHECK(on.inactive == 2);  // one of the three is in use
    // Pins the current formula, (now - activation) + duration: 100 + 600.
    CHECK(on.remaining == 700);
    CHECK(!on.permanent);

    CHECK(r.ok());
    CHECK(r.i16() == 0 && !r.ok());  // nothing after the last entry
}

void composer_uses_component_effects_in_order() {
    hotel::User u;
    UserEffectComponent c(u);
    for (int id : {12, 4, 30}) c.create_effect(id);
    auto bytes = compose(c.effects());
    hotel::Reader r(bytes);
    r.i32();
    r.i16();
    CHECK(r.i32() == 3);
    CHECK(read_entry(r).effect == 12);
    CHECK(read_entry(r).effect == 4);
    CHECK(read_entry(r).effect == 30);
    CHECK(r.ok());
}

void composer_fails_when_buffer_too_small() {
    std::vector<UserEffect> effects{{.effect = 1}, {.effect = 2}};
    std::vector<uint8_t> buf(20);
    hotel::Writer w(buf);
    CHECK(!hotel::UserEffectsListComposer{effects}.compose(w));
}

}  // namespace

int main() {
    struct Test {
        const char* name;
        void (*fn)();
    };
    const Test tests[] = {
        {"create_effect_adds_with_default_duration", create_effect_adds_with_default_duration},
        {"create_effect_with_duration", create_effect_with_duration},
        {"create_effect_again_adds_one_more", create_effect_again_adds_one_more},
        {"create_effect_total_stops_at_100", create_effect_total_stops_at_100},
        {"find_missing_and_present", find_missing_and_present},
        {"effects_keep_insertion_order_one_per_id", effects_keep_insertion_order_one_per_id},
        {"create_effect_pointer_is_the_stored_effect_after_growth", create_effect_pointer_is_the_stored_effect_after_growth},
        {"add_effect_copies_every_field", add_effect_copies_every_field},
        {"add_effect_keeps_the_existing_one", add_effect_keeps_the_existing_one},
        {"offline_user_keeps_the_effect", offline_user_keeps_the_effect},
        {"composer_empty_list", composer_empty_list},
        {"composer_writes_each_kind_of_effect", composer_writes_each_kind_of_effect},
        {"composer_uses_component_effects_in_order", composer_uses_component_effects_in_order},
        {"composer_fails_when_buffer_too_small", composer_fails_when_buffer_too_small},
    };
    for (const Test& t : tests) {
        reset();
        const int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
