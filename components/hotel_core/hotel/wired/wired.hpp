// Wired, as Arcturus's WiredHandler does it as Nitro sees it: boxes stacked on a tile make a stack, a trigger setting off the effects
// on its tile when every condition there holds. Each box keeps what its dialog last saved (Room::WiredBox: ints, text, items and a
// delay), with the room; clicking one, with rights, opens its dialog and lights it up, as going off does.
//
// Every kind of Arcturus's opens its dialog and saves; those that do something here:
//   triggers    wf_trg_says_something: a user says the word (the room hears nothing; the user alone sees what they said)
//   conditions  wf_cnd_has_furni_on: something stands on the chosen furniture (any of it, or all)
//   effects     wf_act_show_message: the user who set it off is whispered the message
// The others' stacks never go off, and their conditions hold. Arcturus's extras (random, unseen, or-eval) are boxes that do nothing.
#pragma once

namespace hotel {

struct Hotel;
class Router;

struct Room;
struct RoomItem;

// Wired furniture (Arcturus's InteractionWired): a trigger, condition, effect or extra.
bool is_wired(const RoomItem& item);

// Arcturus's setHideWired (:hidewired): wired furniture leaves everyone's view of the room, or comes back into it.
void hide_wired(Hotel& h, Room& room, bool hidden);

void listen_wired(Hotel& h);
void route_wired(Router& router);

}  // namespace hotel
