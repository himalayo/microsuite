// A group's saved record (hotel/persist's groups hash), as JSON: its fields, who is in it with their rank and since when, and who
// wears its badge (Arcturus's users_settings.guild_id, saved here so a favourite is always a group the user is in).
#pragma once

struct cJSON;

namespace hotel {

struct Group;
struct Hotel;

void group_to_record(const Hotel& h, const Group& g, cJSON* record);
// Fills in a group just restored into the store, and links it to its room and members (link_group). Users and rooms are loaded
// before groups.
void group_from_record(Hotel& h, const cJSON* record, Group& g);

}  // namespace hotel
