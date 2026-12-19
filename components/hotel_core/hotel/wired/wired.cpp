#include "hotel/wired/wired.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cJSON.h"
#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/common/record.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/common/text.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/settings.hpp"
#include "hotel/wired/boxes.hpp"
#include "hotel/wired/engine.hpp"
#include "hotel/wired/state.hpp"

namespace hotel {

namespace {

namespace out = packets::out;
using WiredBox = RoomWired::Box;

constexpr size_t MAX_ITEMS = wired::MAX_PICKED;
constexpr int32_t MAX_DELAY = 20;         // hotel.wired.max_delay, in half seconds
constexpr size_t MAX_MESSAGE = 100;       // hotel.wired.message.max_length
constexpr size_t MAX_INTS = 16, MAX_TEXT = 512;

using wired::Kind;
using wired::Role;
using wired::kind_of;
using wired::light_up;

// The room's box with this id, of this role; nullptr when there is none.
RoomItem* box_in(Room& room, int32_t id, Role role, const Kind** kind = nullptr) {
    RoomItem* item = find_item(room, id);
    const Kind* k = item && item->on_floor() ? kind_of(*item) : nullptr;
    if (!k || k->role != role) return nullptr;
    if (kind) *kind = k;
    return item;
}

// What the room's boxes on the tile are, of this role.
std::vector<RoomItem*> stack_of(Room& room, int32_t x, int32_t y, Role role) {
    std::vector<RoomItem*> found;
    for (RoomItem& item : room.items)
        if (item.on_floor() && item.x == x && item.y == y)
            if (const Kind* k = kind_of(item); k && k->role == role) found.push_back(&item);
    return found;
}

// ---- composers ----

// [bool false][int32 max items][int32 n][int32 item]*[int32 sprite][int32 id][str text][int32 n][int32]*[int32 0][int32 code], then
// the role's: a trigger's and a condition's [int32 0][int32 0], an effect's [int32 delay][int32 n][int32 sprite]* (the triggers on its
// tile that are set off by no one, when it needs someone). Arcturus's Wired*DataComposer.
class WiredDataComposer : public Composer {
public:
    WiredDataComposer(uint16_t header, const RoomItem& item, const Kind& kind, const WiredBox& box, std::vector<int32_t> invalid)
        : Composer(header), item_(item), kind_(kind), box_(box), invalid_(std::move(invalid)) {}
protected:
    void body(Writer& w) const override {
        w.boolean(false).i32(int32_t(MAX_ITEMS)).i32(int32_t(box_.items.size()));
        for (int32_t id : box_.items) w.i32(id);
        w.i32(item_.definition->sprite_id()).i32(item_.id).str(box_.text).i32(int32_t(box_.ints.size()));
        for (int32_t i : box_.ints) w.i32(i);
        w.i32(0).i32(kind_.code);
        if (kind_.role != Role::Effect) {
            w.i32(0).i32(0);
            return;
        }
        w.i32(box_.delay).i32(int32_t(invalid_.size()));
        for (int32_t s : invalid_) w.i32(s);
    }
private:
    const RoomItem& item_;
    const Kind& kind_;
    const WiredBox& box_;
    std::vector<int32_t> invalid_;
};

class WiredSavedComposer : public Composer {
public:
    WiredSavedComposer() : Composer(out::WIRED_SAVED) {}
protected:
    void body(Writer&) const override {}
};

// [str message]: Arcturus's UpdateFailedComposer.
class WiredErrorComposer : public Composer {
public:
    explicit WiredErrorComposer(std::string message) : Composer(out::WIRED_ERROR), message_(std::move(message)) {}
protected:
    void body(Writer& w) const override { w.str(message_); }
private:
    std::string message_;
};

// ---- listeners ----

// Whether a says-something trigger in the room would hear the line and set its stack off, looked at only (Turbo's HidesAsync and
// WouldPassAsync): nothing lights up.
bool would_hear(Room& room, const RoomUnit& unit, std::string_view said) {
    const WiredEvent event = WiredEvent::said(unit.id, std::string(said));
    const RoomWired& w = wired::indexed(room);
    for (int32_t id : w.triggers) {
        const RoomItem* trigger = room.items.find(id);
        const auto box = w.boxes.find(id);
        if (trigger && box != w.boxes.end() && wired::hears(room, *trigger, box->second, event) &&
            wired::conditions_hold(room, *trigger, event))
            return true;
    }
    return false;
}

// rooms.Chat's Hearing step: a trigger that would hear the line claims it, and the room hears nothing (the user alone sees it).
core::Reply on_hearing(Hotel& h, RoomChatLine& line, core::Ticket) {
    const Speaker s = speaker_of(h, line);
    if (s.unit && would_hear(*s.room, *s.unit, line.message)) return core::Reply::now({core::Verdict::Claim, ChatSequence::WIRED});
    return core::Reply::now();
}

// Got as far as the Hearing step: the room's wired hears the line on its next tick.
void on_heard(Hotel& h, const UnitHeard& e) {
    hear_wired(h, e.room.id, WiredEvent::said(e.unit.id, std::string(e.message)));
}

// Clicked, with rights: its dialog opens, and it lights up.
void on_clicked(Hotel&, const FurnitureClicked& e) {
    const Kind* k = kind_of(e.item);
    if (!k || k->role == Role::Extra || !has_rights(e.room, e.user)) return;
    static const WiredBox none;
    auto at = wired_of(e.room).boxes.find(e.item.id);
    const WiredBox& box = at == wired_of(e.room).boxes.end() ? none : at->second;
    std::vector<int32_t> invalid;
    if (k->role == Role::Effect && k->by_unit)
        for (RoomItem* t : stack_of(e.room, e.item.x, e.item.y, Role::Trigger))
            if (const Kind* tk = kind_of(*t); tk && !tk->by_unit) invalid.push_back(t->definition->sprite_id());
    const uint16_t header = k->role == Role::Trigger ? out::WIRED_TRIGGER_DATA
                            : k->role == Role::Condition ? out::WIRED_CONDITION_DATA
                                                         : out::WIRED_EFFECT_DATA;
    send_to(e.user, WiredDataComposer{header, e.item, *k, box, std::move(invalid)});
    light_up(e.room, e.item);
}

// Picked up: it forgets what it was set to (onPickUp).
void on_picking_up(Hotel& h, const FurniturePickingUp& e) {
    if (wired_of(e.room).boxes.erase(e.item.id)) h.rooms.changed(e.room);
    std::erase_if(wired_of(e.room).delayed, [&](const RoomWired::Delayed& d) { return d.effect_id == e.item.id; });
}

void on_unloading(Hotel&, const RoomItemsUnloading& e) {
    wired_of(e.room).queue.clear();
    wired_of(e.room).delayed.clear();
}

void on_saving(Hotel&, const RoomSaving& e) {
    using namespace record;
    if (wired_of(e.room).boxes.empty()) return;
    cJSON* list = cJSON_CreateArray();
    for (const auto& [id, box] : wired_of(e.room).boxes) {
        cJSON* x = cJSON_CreateObject();
        add(x, "id", id);
        cJSON* ints = cJSON_CreateArray();
        for (int32_t i : box.ints) cJSON_AddItemToArray(ints, cJSON_CreateNumber(i));
        cJSON_AddItemToObject(x, "ints", ints);
        add(x, "text", box.text);
        cJSON* items = cJSON_CreateArray();
        for (int32_t i : box.items) cJSON_AddItemToArray(items, cJSON_CreateNumber(i));
        cJSON_AddItemToObject(x, "items", items);
        if (box.delay) add(x, "delay", box.delay);
        cJSON_AddItemToArray(list, x);
    }
    cJSON_AddItemToObject(e.record, "wired", list);
}

std::vector<int32_t> ints_of(const cJSON* a, size_t max) {
    std::vector<int32_t> out;
    const cJSON* x = nullptr;
    cJSON_ArrayForEach(x, a) {
        if (out.size() >= max) break;
        if (cJSON_IsNumber(x)) out.push_back(int32_t(x->valuedouble));
    }
    return out;
}

void on_loading(Hotel&, const RoomLoading& e) {
    using namespace record;
    wired_of(e.room).boxes.clear();
    wired_of(e.room).queue.clear();
    wired_of(e.room).delayed.clear();
    const cJSON* x = nullptr;
    cJSON_ArrayForEach(x, item(e.record, "wired")) {
        const int32_t id = int32(x, "id", 0);
        if (id <= 0) continue;
        WiredBox box{.ints = ints_of(item(x, "ints"), MAX_INTS), .text = string(x, "text"), .items = ints_of(item(x, "items"), MAX_ITEMS),
                     .delay = std::clamp<int32_t>(int32(x, "delay", 0), 0, MAX_DELAY)};
        if (box.text.size() > MAX_TEXT) box.text.resize(MAX_TEXT);
        wired_of(e.room).boxes[id] = std::move(box);
    }
}

// ---- saving a box ----

// InteractionWired.readSettings: [int32 n][int32]*[str text][int32 n][int32 item]*, an effect's [int32 delay], [int32 selection code].
bool read_settings(Reader& r, bool effect, WiredBox& box) {
    const int32_t n = r.i32();
    for (int32_t i = 0; i < n && r.ok(); i++) {
        const int32_t v = r.i32();
        if (box.ints.size() < MAX_INTS) box.ints.push_back(v);
    }
    box.text = std::string(r.str());
    const int32_t m = r.i32();
    for (int32_t i = 0; i < m && r.ok(); i++) {
        const int32_t v = r.i32();
        if (box.items.size() <= MAX_ITEMS) box.items.push_back(v);  // one over the limit: what saveData refuses
    }
    if (effect) box.delay = r.i32();
    r.i32();
    return r.ok() && n >= 0 && m >= 0;
}

// Arcturus's rights for the wired save events: rights in the room, or staff who move furniture anywhere.
bool may_save(const Room& room, const User& u) { return has_rights(room, u) || u.rank().move_rotate == Access::Yes; }

// The kind's saveData: an error to show, or "" when it saves.
std::string check(Hotel& h, Room& room, const Kind& kind, WiredBox& box, const User& u) {
    const std::string_view what = kind.role == Role::Trigger ? "trigger" : "condition";
    const std::string failed = "There was an error while saving that " + std::string(what);
    if (kind.accepts && !kind.accepts(box)) return failed;
    if (kind.role == Role::Effect) {
        if (box.delay > MAX_DELAY) return "Delay too long";
        if (box.delay < 0) box.delay = 0;
        if (kind.message) {  // WiredEffectWhisper's: filtered, cut to length
            filter_room_chat(room, u, box.text);
            if (text::chars(box.text) > MAX_MESSAGE) box.text = std::string(text::cut_chars(box.text, MAX_MESSAGE));
        }
    }
    if (box.items.size() > MAX_ITEMS) box.items.resize(MAX_ITEMS);
    std::erase_if(box.items, [&room](int32_t id) { return !find_item(room, id); });
    if (box.text.size() > MAX_TEXT) box.text.resize(MAX_TEXT);
    (void)h;
    return "";
}

bool on_save(Hotel& h, Connection& c, Reader& r, Role role) {
    const int32_t id = r.i32();
    WiredBox box;
    if (!read_settings(r, role == Role::Effect, box)) return false;
    User& u = *c.user;
    if (!u.room || !may_save(*u.room, u)) return true;
    Room& room = *u.room;
    const Kind* kind = nullptr;
    RoomItem* item = box_in(room, id, role, &kind);
    if (!item) {
        if (role == Role::Effect) send_to(u, WiredErrorComposer{"Wired effect with item id " + std::to_string(id) + " not found in room"});
        return true;
    }
    if (const std::string error = check(h, room, *kind, box, u); !error.empty()) {
        // An effect that fails says why; a trigger or condition that fails, its own words.
        send_to(u, WiredErrorComposer{error});
        return true;
    }
    wired_of(room).boxes[id] = std::move(box);
    h.rooms.changed(room);
    send_to(u, WiredSavedComposer{});
    return true;
}

bool on_save_trigger(Hotel& h, Connection& c, Reader& r) { return on_save(h, c, r, Role::Trigger); }
bool on_save_condition(Hotel& h, Connection& c, Reader& r) { return on_save(h, c, r, Role::Condition); }
bool on_save_effect(Hotel& h, Connection& c, Reader& r) { return on_save(h, c, r, Role::Effect); }

}  // namespace

bool is_wired(const RoomItem& item) { return kind_of(item) != nullptr; }

namespace {

// Room::hide_wired changed: the room shown its wired gone, or back.
void on_wired_hidden(Hotel& h, const RoomWiredHidden& e) {
    Room& room = e.room;
    const bool hidden = e.hidden;
    // Arcturus goes through its triggers, effects, conditions and extras, in that order.
    for (const Role role : {Role::Trigger, Role::Effect, Role::Condition, Role::Extra}) {
        const auto of_role = [role](const RoomItem& item) {
            const Kind* k = kind_of(item);
            return k && k->role == role;
        };
        if (hidden) {
            for (const RoomItem& item : room.items)
                if (item.on_floor() && of_role(item)) send_room(room, FloorItemRemovedComposer{item});
        } else {
            send_room(room, RoomFloorItemsComposer{room, h.users, of_role});
        }
    }
}

}  // namespace

void listen_wired(Hotel& h) {
    wired::register_core_kinds();
    wired::join_runs(h);
    set_wired_boxes(is_wired);
    h.rooms.events.listen<RoomWiredHidden>(on_wired_hidden);
    h.rooms.chat.join(ChatSequence::Step::Hearing, on_hearing);
    h.rooms.events.listen<UnitHeard>(on_heard);
    h.rooms.events.listen<FurnitureClicked>(on_clicked);
    h.rooms.events.listen<FurniturePickingUp>(on_picking_up);
    h.rooms.events.listen<RoomItemsUnloading>(on_unloading);
    h.rooms.events.listen<RoomSaving>(on_saving);
    h.rooms.events.listen<RoomLoading>(on_loading);
}

void route_wired(Router& router) {
    namespace in = packets::in;
    router.add(in::WIRED_TRIGGER_SAVE, on_save_trigger);
    router.add(in::WIRED_CONDITION_SAVE, on_save_condition);
    router.add(in::WIRED_EFFECT_SAVE, on_save_effect);
}

}  // namespace hotel
