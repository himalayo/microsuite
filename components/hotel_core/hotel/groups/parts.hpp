// The badge editor's parts, and the colours groups are shown with: read-only data in Redis (hotel/groups/groups.hpp).
#pragma once

namespace hotel {

struct Hotel;
struct User;

// The symbol and background colours into GroupStore::colours, once: when the first group is made or loaded (hotel/groups/membership.hpp),
// and again by housekeeping while Redis could not be read.
void load_group_colours(Hotel& h);

// GroupParts to the user, after a Redis round trip (Arcturus's GuildPartsComposer).
void send_badge_parts(Hotel& h, User& u);

}  // namespace hotel
