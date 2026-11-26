// The new-user tour, as Arcturus's UserNuxEvent: help bubbles pointing at the client's buttons, one at a time. It begins the first
// time the user enters a room of their own (hotel/rooms/entry.cpp), and each NewUserExperienceScriptProceed shows the next. The
// steps are counted from the first again at every login (Arcturus's nuxStep is not saved); only whether the tour has begun
// (User::nux) is.
#pragma once

#include "hotel/events.hpp"

namespace hotel {

struct Hotel;
class Reader;

struct Connection;
struct User;

// The next step's help bubble (InClientLink), and the tour begun. Past the last step: Arcturus's lobby offer, for a user whose
// tour had begun before this login (its nuxReward), else nothing.
void show_next_tour_step(User& u);

// NewUserExperienceScriptProceed: show_next_tour_step.
bool on_tour_proceed(Hotel& h, Connection& c, Reader& r);

// On UserLoggedIn: the tour's steps from the first again.
void listen_tour(Events& events);

}  // namespace hotel
