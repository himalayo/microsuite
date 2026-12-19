#include "hotel/wired/boxes.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <variant>

#include "hotel/hotel.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"

namespace hotel::wired {

namespace {

namespace out = packets::out;

constexpr int32_t BUBBLE_WIRED = 34;

// Arcturus's boxes, each to the client: its type, role, dialog, and whether someone sets it off or it needs someone.
struct CoreKind {
    std::string_view type;
    Role role;
    int32_t code = 0;
    bool by_unit = false;
};

constexpr CoreKind CORE_KINDS[] = {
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


uint32_t tile_key(int32_t x, int32_t y) { return uint32_t(uint16_t(y)) << 16 | uint16_t(x); }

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

// wf_cnd_has_furni_on: something stands on the chosen furniture, any of it (ints[0] 0) or all (1); none chosen, it holds.
bool furni_has_furni(Room& room, const RoomItem&, const Box& box, const WiredEvent&) {
    std::vector<const RoomItem*> items;
    for (int32_t id : box.items)
        if (const RoomItem* i = find_item(room, id)) items.push_back(i);
    if (items.empty()) return true;
    const bool all = !box.ints.empty() && box.ints[0] == 1;
    const auto on = [&room](const RoomItem* i) { return has_furni_on(room, *i); };
    return all ? std::ranges::all_of(items, on) : std::ranges::any_of(items, on);
}

// ---- placeholders ----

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

void whisper(User& u, RoomUnit& unit, std::string_view message) {
    send_to(u, RoomChatComposer{out::ROOM_USER_WHISPER, unit.id, message, chat_emotion(message), BUBBLE_WIRED});
}

// ---- commands ----

bool carry_out_whisper(Hotel& h, Room& room, const WiredWhisper& c) {
    if (c.text.empty()) return false;
    const std::string counted = with_counts(h, c.text);
    if (c.unit_id == 0) {
        bool any = false;
        for (RoomUnit& other : room.users()) whisper(*other.user, other, with_user(counted, *other.user)), any = true;
        return any;
    }
    RoomUnit* unit = room.unit_by_id(c.unit_id);
    if (!unit || !unit->user) return false;
    whisper(*unit->user, *unit, with_user(counted, *unit->user));
    if (is_idle(*unit)) un_idle(room, *unit);
    return true;
}


// ---- the room's own triggers and effects ----

// wf_trg_says_something: the line has the text, whatever its case; only from the room's owner when ints[0] is 1.
bool says_something(Room& room, const RoomItem&, const Box& box, const WiredEvent& event) {
    if (box.text.empty()) return false;
    std::string lower(event.text), key(box.text);
    for (char& ch : lower) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    for (char& ch : key) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    if (lower.find(key) == std::string::npos) return false;
    const bool owner_only = !box.ints.empty() && box.ints[0] == 1;
    const RoomUnit* unit = event.unit_id ? room.unit_by_id(event.unit_id) : nullptr;
    return !owner_only || (unit && unit->user && unit->user->id == room.owner_id);
}

// wf_act_show_message: whispered to who set it off, or to everyone in the room when no one did. Someone who set it off and is gone
// is whispered nothing.
std::vector<WiredCommand> show_message(Hotel&, Room& room, const RoomItem&, const Box& box, const WiredEvent& event) {
    if (box.text.empty()) return {};
    if (event.unit_id) {
        const RoomUnit* unit = room.unit_by_id(event.unit_id);
        if (!unit || !unit->user) return {};
    }
    return {WiredWhisper{event.unit_id, box.text}};
}

}  // namespace

bool Kinds::add(Kind kind) {
    if (kind.type.empty()) return false;
    std::string type = kind.type;
    by_type_.insert_or_assign(std::move(type), std::move(kind));
    return true;
}

void Kinds::remove(std::string_view type) {
    if (auto it = by_type_.find(type); it != by_type_.end()) by_type_.erase(it);
}

const Kind* Kinds::find(std::string_view type) const {
    const auto it = by_type_.find(type);
    return it == by_type_.end() ? nullptr : &it->second;
}

Kinds& kinds() {
    static Kinds k;
    return k;
}

void register_core_kinds() {
    for (const CoreKind& c : CORE_KINDS) {
        Kind k;
        k.type = std::string(c.type), k.role = c.role, k.code = c.code, k.by_unit = c.by_unit;
        k.message = c.role == Role::Effect && c.code == 7 && c.type != "wf_act_give_respect";  // WiredEffectWhisper's dialog
        if (c.type == "wf_trg_says_something") {
            k.listens = WiredEvent::Kind::Said, k.hears = says_something;
            k.accepts = [](const Box& b) { return !b.ints.empty(); };
        }
        if (c.type == "wf_cnd_has_furni_on") {
            k.holds = furni_has_furni;
            k.accepts = [](const Box& b) { return !b.ints.empty() && b.items.size() <= MAX_PICKED; };
        }
        if (c.type == "wf_act_show_message") k.plan = show_message;
        kinds().add(std::move(k));
    }
}

const Kind* kind_of(const RoomItem& item) { return item.definition ? kinds().find(item.definition->interaction()) : nullptr; }

void light_up(Room& room, RoomItem& item) {
    if (room.hide_wired) return;  // nothing to see
    item.extradata = item.extradata == "1" ? "0" : "1";
    send_item_state(room, item);
}

const RoomWired& indexed(Room& room) {
    RoomWired& w = wired_of(room);
    if (w.indexed == room.items.version()) return w;
    w.stacks.clear();
    w.triggers.clear();
    for (const RoomItem& item : room.items) {
        const Kind* k = item.on_floor() ? kind_of(item) : nullptr;
        if (!k || k->role == Role::Extra) continue;
        RoomWired::Stack& s = w.stacks[tile_key(item.x, item.y)];
        switch (k->role) {
            case Role::Trigger: s.triggers.push_back(item.id), w.triggers.push_back(item.id); break;
            case Role::Condition: s.conditions.push_back(item.id); break;
            case Role::Effect: s.effects.push_back(item.id); break;
            case Role::Extra: break;
        }
    }
    w.indexed = room.items.version();
    return w;
}

bool hears(Room& room, const RoomItem& trigger, const Box& box, const WiredEvent& event) {
    const Kind* k = kind_of(trigger);
    return k && k->role == Role::Trigger && k->hears && k->listens == event.kind && k->hears(room, trigger, box, event);
}

bool conditions_hold(Room& room, const RoomItem& trigger, const WiredEvent& event) {
    const RoomWired& w = indexed(room);
    const auto stack = w.stacks.find(tile_key(trigger.x, trigger.y));
    if (stack == w.stacks.end()) return true;
    static const Box none;
    for (int32_t id : stack->second.conditions) {
        const RoomItem* c = room.items.find(id);
        const Kind* k = c ? kind_of(*c) : nullptr;
        if (!k || !k->holds) continue;
        const auto box = w.boxes.find(id);
        if (!k->holds(room, *c, box == w.boxes.end() ? none : box->second, event)) return false;
    }
    return true;
}

std::vector<WiredCommand> plan(Hotel& h, Room& room, const RoomItem& effect, const Box& box, const WiredEvent& event) {
    const Kind* k = kind_of(effect);
    if (!k || k->role != Role::Effect || !k->plan) return {};
    return k->plan(h, room, effect, box, event);
}

bool carry_out(Hotel& h, Room& room, const WiredCommand& command) {
    if (const auto* c = std::get_if<WiredWhisper>(&command)) return carry_out_whisper(h, room, *c);
    return false;
}

}  // namespace hotel::wired
