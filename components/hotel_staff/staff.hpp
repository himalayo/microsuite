// The staff's chat commands, as Arcturus-Community's (its habbohotel/commands): alerts, currencies and badges given, users muted,
// kicked, summoned, frozen and spoken for, and the staff's own avatar tricks. A client of the hotel's API of its own, apart from the
// members' commands (hotel_commands), with more granted: what a staff command does to others, and to the whole hotel.
#pragma once

#include <memory>

#include "commands.hpp"

namespace staff {

// What the staff's commands may ask of the hotel: the members' grants, and what moves value, speaks to the hotel, or sanctions.
hotel::api::Grants staff_grants();

// Arcturus's staff commands, added in the hotel's order.
void add_staff_commands(commands::Commands& commands);

// The staff's chat commands, connected to the hotel's API until they are destroyed (before the hotel): what a platform makes at
// start, after the members' (commands::start), and keeps.
std::unique_ptr<commands::Commands> start(hotel::api::Api& api,
                                          hotel::api::Local::Runs runs = hotel::api::Local::Runs::OwnThread);

}  // namespace staff
