// Telling the rest of the hotel what changed about users. A User's watched fields record their changes (see changed:: in
// hotel/users/users.hpp); once the event that made them is done (a packet, an RCON command, a Redis reply), flush_user_changes hands each
// changed user to every listener, once, with all of that event's changes together. Listeners are a fixed list in user_events.cpp,
// so there is nothing to register and nothing allocated.
//
// The flush runs from a task posted on the first change, so no entry point has to remember to call it; housekeeping calls it too,
// in case the post failed. A listener may change users itself: those changes go to the next flush.
#pragma once

namespace hotel {

void flush_user_changes();

}  // namespace hotel
