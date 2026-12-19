#include "hotel/wired/engine.hpp"

#include <algorithm>
#include <utility>

#include "core/clock.hpp"
#include "platform/platform.hpp"
#include "hotel/hotel.hpp"
#include "hotel/wired/boxes.hpp"
#include "hotel/wired/state.hpp"

namespace hotel {

namespace {

constexpr int64_t HALF_SECOND_MS = 500;  // a box's delay is in half seconds

int64_t now_ms() { return core::now_us() / 1000; }

// The room, when its wired may run: loaded, with someone in it.
Room* live_room(Hotel& h, int32_t room_id) {
    Room* room = h.rooms.find(room_id);
    return room && room->loaded && room->has_users() ? room : nullptr;
}

void mark_busy(Hotel& h, int32_t room_id) {
    if (std::ranges::find(h.wired.busy, room_id) == h.wired.busy.end()) h.wired.busy.push_back(room_id);
}

// Matching: the first trigger on the tile that hears the event, then the conditions there. Every trigger that hears it flashes,
// conditions or not (Arcturus lit it before looking at them), so they are listed for commit, whatever comes of the run.
core::Reply on_matching(Hotel& h, WiredRun& run, core::Ticket) {
    const core::Reply not_met = core::Reply::now({core::Verdict::Cancel, WiredRunSequence::NOT_MET});
    if (run.triggers.empty()) return core::Reply::now();  // a delayed effect's: it was matched when it was queued
    Room* room = live_room(h, run.room_id);
    if (!room) return not_met;
    const RoomWired& w = wired_of(*room);
    for (int32_t id : run.triggers) {
        const RoomItem* trigger = room->items.find(id);
        const auto box = w.boxes.find(id);
        if (!trigger || box == w.boxes.end() || !wired::hears(*room, *trigger, box->second, run.event)) continue;
        run.lit.push_back(id);
        if (!run.trigger_id && wired::conditions_hold(*room, *trigger, run.event)) run.trigger_id = id;
    }
    return run.trigger_id ? core::Reply::now() : not_met;
}

// Effects: what each effect of the stack would do, in its order; a delayed one, that it waits.
core::Reply on_effects(Hotel& h, WiredRun& run, core::Ticket) {
    Room* room = live_room(h, run.room_id);
    if (!room) return core::Reply::now({core::Verdict::Cancel, WiredRunSequence::NOT_MET});
    const RoomWired& w = wired::indexed(*room);
    const bool delayed = run.triggers.empty();
    if (!delayed) {
        const auto stack = w.stacks.find(uint32_t(uint16_t(run.y)) << 16 | uint16_t(run.x));
        if (stack != w.stacks.end()) run.effects = stack->second.effects;
    }
    for (int32_t id : run.effects) {
        const RoomItem* effect = room->items.find(id);
        const auto box = w.boxes.find(id);
        if (!effect || box == w.boxes.end()) continue;
        if (!delayed && box->second.delay > 0) {
            run.planned.push_back({id, {WiredLater{id, box->second.delay * HALF_SECOND_MS}}});
            continue;
        }
        run.planned.push_back({id, wired::plan(h, *room, *effect, box->second, run.event)});
    }
    return core::Reply::now();
}

// A delayed effect queued in the room, for the event; false when the room holds as many as it may.
bool delay(Hotel& h, Room& room, const WiredLater& later, const WiredEvent& event) {
    RoomWired& w = wired_of(room);
    if (w.delayed.size() >= core::WIRED_MAX_DELAYED) {
        LOGW("wired", "room %ld: delayed effect %ld dropped, %zu waiting", long(room.id), long(later.effect_id), w.delayed.size());
        return false;
    }
    w.delayed.push_back({now_ms() + later.delay_ms, later.effect_id, event});
    mark_busy(h, room.id);
    return true;
}

// The room's queued events heard and its due effects run, each a run, up to a tick's worth of each; true when some are left.
bool tick_room(Hotel& h, Room& room) {
    RoomWired& w = wired_of(room);
    const RoomWired& index = wired::indexed(room);
    for (size_t n = 0; n < core::WIRED_EVENTS_PER_TICK && !w.queue.empty(); n++) {
        WiredEvent event = std::move(w.queue.front());
        w.queue.pop_front();
        // One run for each tile with a trigger of the event's kind, its triggers in the order placed.
        std::vector<WiredRun> runs;
        for (int32_t id : index.triggers) {
            const RoomItem* trigger = room.items.find(id);
            const wired::Kind* kind = trigger ? wired::kind_of(*trigger) : nullptr;
            if (!kind || !kind->hears || kind->listens != event.kind) continue;
            auto run = std::ranges::find_if(runs, [&](const WiredRun& r) { return r.x == trigger->x && r.y == trigger->y; });
            if (run == runs.end()) {
                WiredRun& r = runs.emplace_back();
                r.room_id = room.id, r.event = event, r.x = trigger->x, r.y = trigger->y;
                run = runs.end() - 1;
            }
            run->triggers.push_back(id);
        }
        for (WiredRun& run : runs) h.wired.runs.start(std::move(run));
    }
    const int64_t now = now_ms();
    for (size_t n = 0; n < core::WIRED_DUE_PER_TICK; n++) {
        const auto due = std::ranges::find_if(w.delayed, [now](const RoomWired::Delayed& d) { return d.due_ms <= now; });
        if (due == w.delayed.end()) break;
        RoomItem* effect = room.items.find(due->effect_id);
        WiredRun run;
        run.room_id = room.id, run.event = std::move(due->event);
        if (effect) run.x = effect->x, run.y = effect->y, run.effects = {due->effect_id};
        w.delayed.erase(due);
        if (effect) h.wired.runs.start(std::move(run));
    }
    return !w.queue.empty() || !w.delayed.empty();
}

}  // namespace

bool WiredRunSequence::recheck(Hotel& h, const WiredRun& r) { return live_room(h, r.room_id) != nullptr; }

void WiredRunSequence::commit(Hotel& h, WiredRun& r, const core::Outcome& outcome) {
    Room* room = h.rooms.find(r.room_id);
    if (!room || outcome.kind == core::Outcome::Kind::Aborted) return;
    for (int32_t id : r.lit)
        if (RoomItem* trigger = room->items.find(id)) wired::light_up(*room, *trigger);
    if (outcome.kind != core::Outcome::Kind::Committed) return;
    for (const WiredRun::Planned& p : r.planned) {
        bool did = false;
        for (const WiredCommand& c : p.commands) {
            if (const auto* later = std::get_if<WiredLater>(&c))
                delay(h, *room, *later, r.event);  // waiting is not doing: it flashes when it goes off
            else
                did |= wired::carry_out(h, *room, c);
        }
        if (did)
            if (RoomItem* effect = room->items.find(p.effect_id)) wired::light_up(*room, *effect);
    }
}

bool hear_wired(Hotel& h, int32_t room_id, WiredEvent event) {
    Room* room = live_room(h, room_id);
    if (!room) return false;
    RoomWired& w = wired_of(*room);
    if (w.queue.size() >= core::WIRED_MAX_QUEUED) {
        LOGW("wired", "room %ld: event dropped, %zu queued", long(room_id), w.queue.size());
        return false;
    }
    w.queue.push_back(std::move(event));
    mark_busy(h, room_id);
    return true;
}

void tick_wired(Hotel& h) {
    if (h.wired.busy.empty()) return;
    std::vector<int32_t> busy = std::exchange(h.wired.busy, {});
    for (const int32_t id : busy) {
        Room* room = live_room(h, id);
        if (!room) {
            if (Room* gone = h.rooms.find(id)) wired_of(*gone).queue.clear(), wired_of(*gone).delayed.clear();
            continue;
        }
        if (tick_room(h, *room)) mark_busy(h, id);
    }
    h.wired.async_events.drain(h);
}

namespace wired {

void join_runs(Hotel& h) {
    h.wired.runs.join(WiredRunSequence::Step::Matching, on_matching);
    h.wired.runs.join(WiredRunSequence::Step::Effects, on_effects);
}

}  // namespace wired

}  // namespace hotel
