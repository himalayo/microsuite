// The wired's boxes, within the module. The engine (engine.hpp) knows a box only by its kind, from one registry (kinds()), and asks
// a kind only what it declares: a trigger whether it hears an event, a condition whether it holds, an effect what it would do
// (commands). The room's own kinds are registered here (register_core_kinds); a plugin's (hAPI's Wired service) and, later, Lua's
// are registered the same way, so the engine treats every source alike.
//
// Every kind of Arcturus's opens its dialog and saves; those that do something here:
//   triggers    wf_trg_says_something: a user says the word (the room hears nothing; the user alone sees what they said)
//   conditions  wf_cnd_has_furni_on: something stands on the chosen furniture (any of it, or all)
//   effects     wf_act_show_message: the user who set it off is whispered the message
// The others' stacks never go off, and their conditions hold.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "hotel/wired/engine.hpp"
#include "hotel/wired/state.hpp"

namespace hotel {

struct Hotel;
struct Room;
struct RoomItem;

namespace wired {

enum class Role : uint8_t { Trigger, Condition, Effect, Extra };

constexpr size_t MAX_PICKED = 5;  // furniture a box picks (hotel.wired.furni.selection.count)

using Box = RoomWired::Box;

// A kind of box: what it is to the client and to its stack, and what it does in a run. What it does not declare, it does not do:
// a trigger without hears never sets its stack off, a condition without holds holds, an effect without plan does nothing.
struct Kind {
    std::string type;      // its interaction type, as the definitions have it: the key it is registered under
    Role role = Role::Effect;
    int32_t code = 0;      // which dialog the client opens (Arcturus's Wired*Type codes)
    bool by_unit = false;  // a trigger set off by someone (isTriggeredByRoomUnit), an effect that needs one (requiresTriggeringUser)
    WiredEvent::Kind listens = WiredEvent::Kind::Said;  // a trigger: the events it hears
    bool message = false;  // its text is a message said in the room: filtered as chat, and cut to length as it is saved

    std::function<bool(const Box&)> accepts;  // whether a save is taken (Arcturus's saveData), past the checks every box has

    std::function<bool(Room&, const RoomItem& trigger, const Box&, const WiredEvent&)> hears;
    std::function<bool(Room&, const RoomItem& condition, const Box&, const WiredEvent&)> holds;
    std::function<std::vector<WiredCommand>(Hotel&, Room&, const RoomItem& effect, const Box&, const WiredEvent&)> plan;
};

// Every kind the hotel knows, by type. One registry for the process: a kind is what furniture of its type is, whichever hotel.
class Kinds {
public:
    // Registered, in place of any of the same type (a plugin's taking a core kind's type); false for an empty type.
    bool add(Kind kind);
    // Gone, if registered: furniture of the type is no longer wired.
    void remove(std::string_view type);
    const Kind* find(std::string_view type) const;

private:
    struct Hash {
        using is_transparent = void;
        size_t operator()(std::string_view s) const { return std::hash<std::string_view>{}(s); }
    };
    std::unordered_map<std::string, Kind, Hash, std::equal_to<>> by_type_;
};

Kinds& kinds();

// The room's own kinds, Arcturus's every box: registered once, before the hotel opens.
void register_core_kinds();

const Kind* kind_of(const RoomItem& item);

// The box lights up (its state flips), shown to the room: Arcturus's activateBox.
void light_up(Room& room, RoomItem& item);

// The room's stacks, found again if its furniture changed since.
const RoomWired& indexed(Room& room);

// The trigger, set as box, hears the event: its kind listens to the event's, and says so.
bool hears(Room& room, const RoomItem& trigger, const Box& box, const WiredEvent& event);

// Every condition on the trigger's tile holds, for the event.
bool conditions_hold(Room& room, const RoomItem& trigger, const WiredEvent& event);

// What the effect, set as box, would do for the event; nothing done yet. None: it would do nothing.
std::vector<WiredCommand> plan(Hotel& h, Room& room, const RoomItem& effect, const Box& box, const WiredEvent& event);

// The command carried out in the room, as it is now: whether it did anything. WiredLater is the engine's.
bool carry_out(Hotel& h, Room& room, const WiredCommand& command);

// The room's own participants in wired.Run's steps, joined at start-up (engine.cpp).
void join_runs(Hotel& h);

}  // namespace wired

}  // namespace hotel
