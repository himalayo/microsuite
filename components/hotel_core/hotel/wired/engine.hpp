// The wired engine, as hAPI's spec has it ("Wired"), with Turbo's behaviour: what a room's wired hears is queued in the room and heard
// on its next wired tick (tick_wired, every WIRED_TICK_US), never in place. Each stack it sets off is a run: the sequence wired.Run,
// keyed by the room, on the wired's own asynchronous bus (Wired::async_events, drained by the tick).
//
//   prepare  Matching: one of the stack's triggers hears the event, and every condition on its tile holds; else CANCEL NOT_MET.
//            Effects: each effect of the stack, in its order, says what it would do, as commands (WiredCommand); nothing is done
//            yet. An effect with a delay is a command too (WiredLater).
//   commit   the commands, in the stack's order, each against the room as the earlier ones left it; an effect that did anything
//            flashes. A delayed effect is queued in the room, and run on its own, as a run of one effect, when it is due.
//
// A plugin's effects (hAPI's WiredEffects) will answer in the Effects step, the run's key held meanwhile; the room's own effects
// answer there at once. Commands are what both do, so whatever changing the room must keep (a moved item reindexed, a gift never
// put back by a snapshot) is kept in the one place that carries them out (hotel/wired/boxes.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/async_events.hpp"
#include "core/config.hpp"
#include "core/sequences.hpp"

namespace hotel {

struct Hotel;

// Turbo's TickMs: Habbo sends what its wired changed once per tick, every ~50 ms (an official client's capture).
constexpr int64_t WIRED_TICK_US = 50'000;

// Something a room's wired hears: values only, never references into the room. Queued in the room, heard on its next wired tick.
struct WiredEvent {
    enum class Kind : uint8_t {
        Said,  // a user's line got as far as the room's wired (rooms.Chat's Hearing step): text
    };
    Kind kind = Kind::Said;
    int32_t unit_id = 0;  // who set it off; 0 for no one
    std::string text;

    static WiredEvent said(int32_t unit_id, std::string text) {
        WiredEvent e;
        e.kind = Kind::Said, e.unit_id = unit_id, e.text = std::move(text);
        return e;
    }
};

// ---- commands: what an effect does (hAPI's spec, "Commands") ----

// A whisper from the wired, in its bubble: to the unit's user, or to every user in the room; %user%, %online_count% and
// %room_count% filled in as it is said.
struct WiredWhisper {
    int32_t unit_id = 0;  // 0: every user in the room
    std::string text;
};

// The effect run on its own once the delay is over, for the same event.
struct WiredLater {
    int32_t effect_id = 0;
    int64_t delay_ms = 0;
};

using WiredCommand = std::variant<WiredWhisper, WiredLater>;

// ---- wired.Run ----

struct WiredRun {
    int32_t room_id = 0;
    WiredEvent event;
    int32_t x = 0, y = 0;            // the stack's tile
    std::vector<int32_t> triggers;   // the triggers of the event's kind on the tile, in the order placed; none for a delayed effect
    int32_t trigger_id = 0;          // Matching: the one that heard it
    std::vector<int32_t> lit;        // Matching: those that heard it, whatever the conditions said; they flash
    std::vector<int32_t> effects;    // Effects: the stack's, in its order; a delayed effect's run: that one, given
    struct Planned {
        int32_t effect_id = 0;
        std::vector<WiredCommand> commands;
    };
    std::vector<Planned> planned;  // Effects: what each would do
};

struct WiredRunSequence {
    using Key = int32_t;  // the room
    using Fields = WiredRun;
    enum class Step : uint8_t {
        Matching,  // the trigger and the conditions (wired): CANCEL NOT_MET
        Effects,   // what each effect would do (wired; a plugin's, later): commands
    };
    static constexpr size_t STEPS = 2;
    enum Reason : int32_t { NOT_MET = 1 };
    static constexpr int64_t DEADLINE_US = WIRED_TICK_US;

    static Key key_of(const WiredRun& r) { return r.room_id; }
    static int64_t deadline_us(Step) { return DEADLINE_US; }
    static bool recheck(Hotel& h, const WiredRun& r);  // the room is still loaded, with users in it
    static void commit(Hotel& h, WiredRun& r, const core::Outcome& outcome);
    static void after(Hotel&, WiredRun&, const core::Outcome&) {}
};

using WiredAsyncEvents = core::AsyncEventBus<Hotel, core::SequenceEvent<WiredRunSequence>>;
using WiredRuns = core::Sequences<Hotel, WiredRunSequence, WiredAsyncEvents>;

// The hotel's wired: its runs, and the rooms with something for the next tick.
struct Wired {
    WiredAsyncEvents async_events;
    // A tick starts at most this many runs in a room; they wait behind each other, on the room's key.
    WiredRuns runs{async_events, core::WIRED_EVENTS_PER_TICK + core::WIRED_DUE_PER_TICK};
    std::vector<int32_t> busy;  // rooms with events queued or delayed effects waiting, each once
};

// The event queued in the room, for its next wired tick: false when the room is not loaded, nobody is in it, or its queue is full.
bool hear_wired(Hotel& h, int32_t room_id, WiredEvent event);

// Every WIRED_TICK_US, on the game thread: each busy room's queued events heard, and its delayed effects that are due run.
void tick_wired(Hotel& h);

}  // namespace hotel
