// Telling the rest of the hotel what changed about users. A User's watched fields record their changes (see changed:: in
// hotel/users/users.hpp); once the event that made them is done (a packet, an RCON command, a Redis reply), flush_user_changes
// publishes UserChanged (hotel/events.hpp) for each changed user, once, with all of that event's changes together.
//
// The flush runs from a task posted on the first change, so no entry point has to remember to call it; housekeeping calls it too,
// in case the post failed. A listener may change users itself: those changes go to the next flush.
#pragma once

namespace hotel {

struct Hotel;

// Called on a user's first change since the listeners were last told (the Hotel's UserStore calls it): has them told once the
// current event is done.
void schedule_user_changes(Hotel& h);

void flush_user_changes(Hotel& h);

}  // namespace hotel
