#include "hotel/wired/wired.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cJSON.h"
#include "core/clock.hpp"
#include "platform/platform.hpp"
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
#include "hotel/wired/state.hpp"

namespace hotel {

namespace {

namespace out = packets::out;
using WiredBox = RoomWired::Box;

constexpr size_t MAX_ITEMS = 5;           // hotel.wired.furni.selection.count
constexpr int32_t MAX_DELAY = 20;         // hotel.wired.max_delay, in half seconds
constexpr size_t MAX_MESSAGE = 100;       // hotel.wired.message.max_length
constexpr size_t MAX_INTS = 16, MAX_TEXT = 512;
constexpr int64_t COOLDOWN_MS = 50;       // InteractionWired.requiredCooldown
constexpr int64_t TICK_MS = 500;
constexpr int32_t BUBBLE_WIRED = 34;

enum class Role { Trigger, Condition, Effect, Extra };

// What a kind of box is to the client and to the stack it is in.
struct Kind {
    std::string_view type;  // its interaction type, as the definitions have it
    Role role;
    int32_t code = 0;        // which dialog the client opens (Arcturus's Wired*Type codes)
    bool by_unit = false;    // a trigger set off by someone (isTriggeredByRoomUnit), an effect that needs one (requiresTriggeringUser)
};

constexpr Kind KINDS[] = {
    {"wf_trg_says_something", Role::Trigger, 0, true},
    {"wf_trg_walks_on_furni", Role::Trigger, 1, true},
    {"wf_trg_walks_off_furni", Role::Trigger, 2, true},
    {"wf_trg_at_given_time", Role::Trigger, 3},
    {"wf_trg_at_time_long", Role::Trigger, 3},
    {"wf_trg_state_changed", Role::Trigger, 4, true},
    {"wf_trg_periodically", Role::Trigger, 6},
    {"wf_trg_enter_room", Role::Trigger, 7, true},
    {"wf_trg_game_starts", Role::Trigger, 8},
    {"wf_trg_game_ends", Role::Trigger, 9},
    {"wf_trg_score_achieved", Role::Trigger, 10, true},
    {"wf_trg_collision", Role::Trigger, 11, true},
    {"wf_trg_period_long", Role::Trigger, 12},
    {"wf_trg_bot_reached_stf", Role::Trigger, 1},
    {"wf_trg_bot_reached_avtr", Role::Trigger, 14, true},
    {"wf_trg_game_team_win", Role::Trigger, 13},
    {"wf_trg_game_team_lose", Role::Trigger, 13},
    {"wf_act_toggle_state", Role::Effect, 0},
    {"wf_blob", Role::Effect, 0},
    {"wf_act_reset_timers", Role::Effect, 1},
    {"wf_act_match_to_sshot", Role::Effect, 3},
    {"wf_act_move_rotate", Role::Effect, 4},
    {"wf_act_give_score", Role::Effect, 6, true},
    {"wf_act_show_message", Role::Effect, 7, true},
    {"wf_act_give_respect", Role::Effect, 7, true},
    {"wf_act_alert", Role::Effect, 7, true},
    {"wf_act_give_handitem", Role::Effect, 7, true},
    {"wf_act_give_effect", Role::Effect, 7, true},
    {"wf_act_teleport_to", Role::Effect, 8, true},
    {"wf_act_join_team", Role::Effect, 9, true},
    {"wf_act_leave_team", Role::Effect, 10},
    {"wf_act_chase", Role::Effect, 11},
    {"wf_act_flee", Role::Effect, 12},
    {"wf_act_move_to_dir", Role::Effect, 13},
    {"wf_act_give_score_tm", Role::Effect, 14},
    {"wf_act_toggle_to_rnd", Role::Effect, 15},
    {"wf_act_move_furni_to", Role::Effect, 16},
    {"wf_act_give_reward", Role::Effect, 17, true},
    {"wf_act_call_stacks", Role::Effect, 18},
    {"wf_act_kick_user", Role::Effect, 19, true},
    {"wf_act_mute_triggerer", Role::Effect, 20, true},
    {"wf_act_bot_teleport", Role::Effect, 21},
    {"wf_act_bot_move", Role::Effect, 22},
    {"wf_act_bot_talk", Role::Effect, 23},
    {"wf_act_bot_give_handitem", Role::Effect, 24, true},
    {"wf_act_bot_follow_avatar", Role::Effect, 25, true},
    {"wf_act_bot_clothes", Role::Effect, 26},
    {"wf_act_bot_talk_to_avatar", Role::Effect, 27, true},
    {"wf_cnd_match_snapshot", Role::Condition, 0},
    {"wf_cnd_furnis_hv_avtrs", Role::Condition, 1},
    {"wf_cnd_trggrer_on_frn", Role::Condition, 2},
    {"wf_cnd_time_more_than", Role::Condition, 3},
    {"wf_cnd_time_less_than", Role::Condition, 4},
    {"wf_cnd_user_count_in", Role::Condition, 5},
    {"wf_cnd_actor_in_team", Role::Condition, 6},
    {"wf_cnd_has_furni_on", Role::Condition, 7},
    {"wf_cnd_stuff_is", Role::Condition, 8},
    {"wf_cnd_actor_in_group", Role::Condition, 10},
    {"wf_cnd_wearing_badge", Role::Condition, 11},
    {"wf_cnd_wearing_effect", Role::Condition, 12},
    {"wf_cnd_not_match_snap", Role::Condition, 13},
    {"wf_cnd_not_hv_avtrs", Role::Condition, 14},
    {"wf_cnd_not_trggrer_on", Role::Condition, 15},
    {"wf_cnd_not_user_count", Role::Condition, 16},
    {"wf_cnd_not_in_team", Role::Condition, 17},
    {"wf_cnd_not_furni_on", Role::Condition, 18},
    {"wf_cnd_not_stuff_is", Role::Condition, 19},
    {"wf_cnd_not_in_group", Role::Condition, 21},
    {"wf_cnd_not_wearing_b", Role::Condition, 22},
    {"wf_cnd_not_wearing_fx", Role::Condition, 23},
    {"wf_cnd_date_rng_active", Role::Condition, 24},
    {"wf_cnd_has_handitem", Role::Condition, 25},
    {"wf_xtra_random", Role::Extra},
    {"wf_xtra_unseen", Role::Extra},
    {"wf_xtra_or_eval", Role::Extra},
};

const Kind* kind_of(const RoomItem& item) {
    if (!item.definition) return nullptr;
    const std::string_view type = item.definition->interaction();
    for (const Kind& k : KINDS)
        if (k.type == type) return &k;
    return nullptr;
}

int64_t now_ms() { return core::now_us() / 1000; }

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

// activateBox: the box lights up (its state flips), shown to the room.
void light_up(Room& room, RoomItem& item) {
    if (room.hide_wired) return;  // nothing to see
    item.extradata = item.extradata == "1" ? "0" : "1";
    send_item_state(room, item);
}

// ---- conditions ----

// WiredConditionFurniHaveFurni: something stands on the item, above its top, on any of its tiles.
bool has_furni_on(Room& room, const RoomItem& item) {
    const double top = item.z + item_height(item);
    const ItemRect r = item_rect(item);
    return std::ranges::any_of(room.items, [&](const RoomItem& other) {
        if (&other == &item || !other.on_floor() || other.z < top) return false;
        const ItemRect o = item_rect(other);
        return o.x < r.x + r.width && r.x < o.x + o.width && o.y < r.y + r.length && r.y < o.y + o.length;
    });
}

bool holds(Room& room, const RoomItem& condition, const WiredBox& box) {
    const std::string_view type = condition.definition->interaction();
    if (type == "wf_cnd_has_furni_on") {
        std::vector<const RoomItem*> items;
        for (int32_t id : box.items)
            if (const RoomItem* i = find_item(room, id)) items.push_back(i);
        if (items.empty()) return true;
        const bool all = !box.ints.empty() && box.ints[0] == 1;
        const auto on = [&room](const RoomItem* i) { return has_furni_on(room, *i); };
        return all ? std::ranges::all_of(items, on) : std::ranges::any_of(items, on);
    }
    return true;
}

// ---- effects ----

void whisper(User& u, RoomUnit& unit, std::string_view message) {
    send_to(u, RoomChatComposer{out::ROOM_USER_WHISPER, unit.id, message, chat_emotion(message), BUBBLE_WIRED});
}

std::string replace_all(std::string s, std::string_view what, std::string_view with) {
    for (size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + with.size())) s.replace(at, what.size(), with);
    return s;
}

// The message with %online_count% and %room_count% filled in. Each count walks every user or room in the hotel, so they are counted
// only when the message has them, and once for everyone it goes to: counted per user it went to, a stack whispering to a full room
// on every chat line walked the hotel's users once for each of them.
std::string with_counts(Hotel& h, std::string_view message) {
    std::string s(message);
    if (s.find("%online_count%") != std::string::npos) {
        size_t online = 0;
        for (const User& x : h.users) online += x.online();
        s = replace_all(std::move(s), "%online_count%", std::to_string(online));
    }
    if (s.find("%room_count%") != std::string::npos) {
        size_t rooms = 0;
        for (const Room& r : h.rooms.all()) rooms += r.active;
        s = replace_all(std::move(s), "%room_count%", std::to_string(rooms));
    }
    return s;
}

std::string with_user(std::string_view message, const User& u) { return replace_all(std::string(message), "%user%", u.username()); }

void set_off(Hotel& h, Room& room, std::string_view type, RoomUnit* unit, std::string_view said, int depth);

// The effect goes off now, for the unit that set its stack off (nullptr for none).
void go_off(Hotel& h, Room& room, RoomItem& effect, RoomUnit* unit, int depth) {
    auto at = wired_of(room).boxes.find(effect.id);
    if (at == wired_of(room).boxes.end()) return;
    WiredBox& box = at->second;
    const std::string_view type = effect.definition->interaction();
    bool done = false;
    if (type == "wf_act_show_message" && !box.text.empty()) {
        if (unit && unit->user) {
            const std::string msg = with_user(with_counts(h, box.text), *unit->user);
            whisper(*unit->user, *unit, msg);
            if (is_idle(*unit)) un_idle(room, *unit);
            done = true;
            // What it whispers is said, as far as the room's triggers hear it (WiredEffectWhisper).
            set_off(h, room, "wf_trg_says_something", unit, msg, depth + 1);
        } else if (!unit) {
            const std::string counted = with_counts(h, box.text);
            for (RoomUnit& other : room.users()) whisper(*other.user, other, with_user(counted, *other.user));
            done = true;
        }
    }
    if (!done) return;
    box.cooldown_ms = now_ms();
    light_up(room, effect);
}

RoomUnit* unit_by_id(Room& room, int32_t id) {
    for (RoomUnit& u : room.units)
        if (u.id == id) return &u;
    return nullptr;
}

// The effect goes off, if it and the unit that set it off (when one did) are still in the room, and someone is.
void go_off_later(Hotel& h, int32_t room_id, int32_t effect_id, int32_t unit_id, int depth) {
    Room* room = h.rooms.find(room_id);
    if (!room || !room->loaded || room->users().empty()) return;
    RoomItem* effect = find_item(*room, effect_id);
    RoomUnit* unit = unit_id ? unit_by_id(*room, unit_id) : nullptr;
    if (!effect || (unit_id && !unit)) return;
    go_off(h, *room, *effect, unit, depth);
}

// ---- triggers ----

bool trigger_fires(Room& room, const RoomItem& trigger, const WiredBox& box, RoomUnit* unit, std::string_view said) {
    const std::string_view type = trigger.definition->interaction();
    if (type == "wf_trg_says_something") {
        if (box.text.empty()) return false;
        std::string lower(said), key(box.text);
        for (char& ch : lower) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        for (char& ch : key) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        if (lower.find(key) == std::string::npos) return false;
        const bool owner_only = !box.ints.empty() && box.ints[0] == 1;
        return !owner_only || (unit && unit->user && unit->user->id == room.owner_id);
    }
    return false;
}

// The trigger's box, when the trigger is of the type, on the floor, set up, off its cooldown, and hears what set it off.
WiredBox* listening(Room& room, const RoomItem& trigger, std::string_view type, RoomUnit* unit, std::string_view said, int64_t now) {
    if (!trigger.definition || trigger.definition->interaction() != type || !trigger.on_floor()) return nullptr;
    auto at = wired_of(room).boxes.find(trigger.id);
    if (at == wired_of(room).boxes.end()) return nullptr;
    WiredBox& box = at->second;
    if (now - box.cooldown_ms < COOLDOWN_MS || !trigger_fires(room, trigger, box, unit, said)) return nullptr;
    return &box;
}

// Every condition on the trigger's tile holds.
bool conditions_hold(Room& room, const RoomItem& trigger) {
    for (RoomItem* c : stack_of(room, trigger.x, trigger.y, Role::Condition)) {
        static const WiredBox none;
        auto cb = wired_of(room).boxes.find(c->id);
        if (!holds(room, *c, cb == wired_of(room).boxes.end() ? none : cb->second)) return false;
    }
    return true;
}

// Whether set_off_now would set anything off, looked at only: nothing lights up, no cooldown starts.
bool would_set_off(Room& room, std::string_view type, RoomUnit* unit, std::string_view said) {
    const int64_t now = now_ms();
    for (const RoomItem& trigger : room.items)
        if (listening(room, trigger, type, unit, said, now) && conditions_hold(room, trigger)) return true;
    return false;
}

// WiredHandler.handle: the room's triggers of the type, one a tile, each with its conditions all holding, set their tiles' effects off
// (each once), at once or after its delay. True when any went off.
bool set_off_now(Hotel& h, Room& room, std::string_view type, RoomUnit* unit, std::string_view said, int depth) {
    if (depth > 8) return false;  // effects saying what sets them off again: they stop here
    const int64_t now = now_ms();
    std::set<std::pair<int32_t, int32_t>> tiles;
    std::vector<int32_t> effects;
    bool fired = false;
    for (RoomItem& trigger : room.items) {
        if (tiles.contains({trigger.x, trigger.y})) continue;
        WiredBox* box = listening(room, trigger, type, unit, said, now);
        if (!box) continue;
        light_up(room, trigger);
        if (!conditions_hold(room, trigger)) continue;
        box->cooldown_ms = now;
        tiles.insert({trigger.x, trigger.y});
        fired = true;
        for (RoomItem* e : stack_of(room, trigger.x, trigger.y, Role::Effect))
            if (std::ranges::find(effects, e->id) == effects.end()) effects.push_back(e->id);
    }
    // As Arcturus's, the effects go off after what set them off is done (its thread pool, here the game thread's queue), those with a
    // delay on the room's ticks.
    for (int32_t id : effects) {
        auto at = wired_of(room).boxes.find(id);
        if (at == wired_of(room).boxes.end() || now - at->second.cooldown_ms < COOLDOWN_MS) continue;
        const int32_t unit_id = unit ? unit->id : 0;
        if (at->second.delay > 0) {
            wired_of(room).pending.push_back({now + at->second.delay * TICK_MS, id, unit_id});
            continue;
        }
        if (!platform::post([&h, room_id = room.id, id, unit_id, depth] { go_off_later(h, room_id, id, unit_id, depth); }))
            LOGW("wired", "effect %ld dropped: game thread queue full", long(id));
    }
    return fired;
}

void set_off(Hotel& h, Room& room, std::string_view type, RoomUnit* unit, std::string_view said, int depth) {
    set_off_now(h, room, type, unit, said, depth);
}

// ---- listeners ----

// rooms.Chat's Hearing step: a trigger that would hear the line claims it, and the room hears nothing (the user alone sees it).
core::Reply on_hearing(Hotel& h, RoomChatLine& line, core::Ticket) {
    const Speaker s = speaker_of(h, line);
    if (s.unit && would_set_off(*s.room, "wf_trg_says_something", s.unit, line.message))
        return core::Reply::now({core::Verdict::Claim, ChatSequence::WIRED});
    return core::Reply::now();
}

// Committed past the Hearing step: the triggers that hear it light up, and those whose conditions hold go off.
void on_heard(Hotel& h, const UnitHeard& e) { set_off_now(h, e.room, "wf_trg_says_something", &e.unit, e.message, 0); }

void on_ticked(Hotel& h, const RoomTicked& e) {
    Room& room = e.room;
    if (wired_of(room).pending.empty()) return;
    const int64_t now = now_ms();
    std::vector<RoomWired::Pending> due;
    std::erase_if(wired_of(room).pending, [&](RoomWired::Pending& p) {
        if (p.due_ms > now) return false;
        due.push_back(std::move(p));
        return true;
    });
    for (const RoomWired::Pending& p : due) go_off_later(h, room.id, p.effect_id, p.unit_id, 0);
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
    std::erase_if(wired_of(e.room).pending, [&](const RoomWired::Pending& p) { return p.effect_id == e.item.id; });
}

void on_unloading(Hotel&, const RoomItemsUnloading& e) { wired_of(e.room).pending.clear(); }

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
    wired_of(e.room).pending.clear();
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
    if (kind.type == "wf_trg_says_something") {
        if (box.ints.empty()) return failed;
    } else if (kind.type == "wf_cnd_has_furni_on") {
        if (box.ints.empty() || box.items.size() > MAX_ITEMS) return failed;
    }
    if (kind.role == Role::Effect) {
        if (box.delay > MAX_DELAY) return "Delay too long";
        if (box.delay < 0) box.delay = 0;
        if (kind.code == 7 && kind.type != "wf_act_give_respect") {  // WiredEffectWhisper's: filtered, cut to length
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
    set_wired_boxes(is_wired);
    h.rooms.events.listen<RoomWiredHidden>(on_wired_hidden);
    h.rooms.chat.join(ChatSequence::Step::Hearing, on_hearing);
    h.rooms.events.listen<UnitHeard>(on_heard);
    h.rooms.events.listen<RoomTicked>(on_ticked);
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
