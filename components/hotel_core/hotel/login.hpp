// Logging in and out: a /hotel connection becoming a user's (SECURE_LOGIN, with a token from POST /api/login), and the user going
// offline when it closes. What the rest of the hotel does about it is theirs, as listeners of UserLoggingIn, UserLoggedIn and
// UserLoggedOut (hotel/events.hpp). A user's login is also their account and sessions, by name (core/accounts.hpp,
// core/sessions.hpp), which follow a rename (UserRenamed).
#pragma once

#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/connection.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

struct Hotel;
class Router;

// [str ticket]: links the connection to the session's user, replacing any older connection of theirs, and sends what Arcturus's
// SecureLoginEvent sends. UserLoggingIn comes before, UserLoggedIn after. A ticket no session has closes the connection.
bool on_secure_login(Hotel& h, Connection& c, Reader& r);

// The connection has closed: its user, if it was still theirs, goes offline (UserLoggedOut).
void release_user(Hotel& h, Connection& c);

// What the user store asks about names (UserStore::Naming): an account's name is taken, only a user whose account can follow them
// may be renamed, and a rename is published as UserRenamed.
UserStore::Naming login_naming(Hotel& h);

// The Hotel's listeners: the account and sessions follow a rename; a user removed is logged out of every connection (the last of
// UserRemoving's listeners, since those before may still send to the user). And the packets.
void listen_login(Hotel& h);
void route_login(Router& router);

// Ended sessions (logged out, expired) close the connections logged in with them.
void listen_ended_sessions(Hotel& h);

}  // namespace hotel
