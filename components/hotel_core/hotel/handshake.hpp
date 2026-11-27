// The handshake's packets besides logging in (hotel/login.hpp): the client's latency ping and its machine id, as Arcturus's PingEvent
// and MachineIDEvent. Neither needs a login.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;
class Router;

// [int32 id]: Pong with the same id.
bool on_client_ping(Hotel& h, Connection& c, Reader& r);

// [str machine id][str fingerprint][str capabilities]: an id that is not a 64-character hash, or that begins with '~', gets a new
// random one (MachineID), which the client keeps. The hotel bans no machines, so it keeps none.
bool on_machine_id(Hotel& h, Connection& c, Reader& r);

void route_handshake(Router& router);

}  // namespace hotel
