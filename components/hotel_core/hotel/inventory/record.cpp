#include "hotel/inventory/record.hpp"

#include <string>
#include <utility>

#include "hotel/hotel.hpp"
#include "hotel/common/record.hpp"
#include "hotel/users/users.hpp"

namespace hotel::inventory {

using namespace record;

void write_item(cJSON* x, const Item& i) {
    add(x, "id", i.id);
    add(x, "definition", i.definition_id);
    add(x, "extradata", i.extradata);
    if (i.limited()) {
        add(x, "limited_number", i.limited_number);
        add(x, "limited_stack", i.limited_stack);
    }
}

Item read_item(const cJSON* x) {
    Item it{int32(x, "id", 0), int32(x, "definition", 0), string(x, "extradata"), int32(x, "limited_number", 0),
            int32(x, "limited_stack", 0)};
    if (it.id <= 0 || it.id == INT32_MAX || it.definition_id <= 0) it.id = 0;
    return it;
}

namespace {

void save(Hotel&, const UserSaving& e) {
    const UserInventory& inv = e.user.inventory;
    cJSON* o = e.record;
    add_objects(o, "badges", inv.badges.badges(), [](cJSON* x, const Badge& b) {
        add(x, "id", b.id);
        add(x, "code", b.code);
        add(x, "slot", b.slot);
    });
    add_objects(o, "items", inv.items.items(), write_item);
    add_objects(o, "club", inv.club.periods(), [](cJSON* x, const ClubPeriod& p) {
        add_time(x, "start", p.start_s);
        add(x, "duration", p.duration_s);
        add_bool(x, "active", p.active);
    });
    add(o, "club_gifts_claimed", inv.club.gifts_claimed());
    add_objects(o, "effects", inv.effects.effects(), [](cJSON* x, const UserEffect& eff) {
        add(x, "effect", eff.effect);
        add(x, "duration", eff.duration);
        if (eff.activated_s) add_time(x, "activated", *eff.activated_s);
        add(x, "total", eff.total);
    });
    add_ids(o, "clothing", inv.wardrobe.clothing());
    add_objects(o, "wardrobe", inv.wardrobe.looks(), [](cJSON* x, const WardrobeLook& l) {
        add(x, "slot", l.slot);
        add(x, "look", l.look);
        add(x, "gender", std::string(1, l.gender));
    });
}

void load(Hotel&, const UserLoading& e) {
    UserInventory& inv = e.user.inventory;
    const cJSON* o = e.record;
    each_object(o, "badges", [&inv](const cJSON* b) {
        const int32_t id = int32(b, "id", 0);
        const std::string code = string(b, "code");
        // Not the last id there is: a later badge's would be past it.
        if (id > 0 && id < INT32_MAX && !code.empty() && !inv.badges.find(code)) inv.badges.restore({id, code, int32(b, "slot", 0)});
    });
    each_object(o, "items", [&inv](const cJSON* i) {
        // As badges: not the last id there is. One the inventory has already is dropped. Past its limit is kept: the limit is on what
        // a user gets, not on what they hold, and what came back past it (a deleted room's furniture, a trade's refused items) would
        // otherwise be lost at the next start. A record's size is bounded where it is read (core::RESP_MAX_BULK).
        if (Item it = read_item(i); it.id != 0) inv.items.restore(std::move(it), true);
    });
    each_object(o, "club", [&inv](const cJSON* p) {
        const int64_t duration = number(p, "duration", 0, 0);
        if (duration > 0) inv.club.restore({time_s(p, "start", -unix_offset_s()), duration, boolean(p, "active", false)});
    });
    inv.club.restore_gifts_claimed(int32_t(number(o, "club_gifts_claimed", 0, 0, INT32_MAX)));
    each_object(o, "effects", [&inv](const cJSON* x) {
        UserEffect effect{.effect = int32(x, "effect", 0), .duration = int32(x, "duration", 0), .total = int32(x, "total", 1)};
        if (cJSON_IsNumber(item(x, "activated"))) effect.activated_s = time_s(x, "activated", 0);
        if (effect.effect > 0) inv.effects.restore(effect);
    });
    each_id(o, "clothing", [&inv](int32_t id) { inv.wardrobe.restore_clothing(id); });
    each_object(o, "wardrobe", [&inv](const cJSON* l) {
        const std::string gender = string(l, "gender", "");
        if (gender.size() == 1) inv.wardrobe.restore_look({int32(l, "slot", 0), string(l, "look", ""), gender[0]});
    });
}

}  // namespace

void listen_record(Events& events) {
    events.listen<UserSaving>(save);
    events.listen<UserLoading>(load);
}

}  // namespace hotel::inventory
