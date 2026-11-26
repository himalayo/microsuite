// The packets about the user themselves: their data, appearance, name, badges, effects, wardrobe, settings, profile, the users they
// ignore, the new-user tour, and their furniture inventory (hotel/protocol/router.hpp).
#pragma once

namespace hotel {

class Router;
void route_users(Router& router);

}  // namespace hotel
