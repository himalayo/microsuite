// The inventory's part of a user's saved record (hotel/common/record.hpp): badges, furniture, Habbo Club periods and gifts,
// avatar effects, clothing and saved outfits, as listeners of UserSaving and UserLoading.
#pragma once

#include "hotel/events.hpp"
#include "hotel/inventory/items.hpp"

struct cJSON;

namespace hotel::inventory {

void listen_record(Events& events);

// A furniture item as the record has it, for another module that keeps the user's items for a while (an open trade's).
void write_item(cJSON* x, const Item& item);
// An item read back; its id is 0 when the record's is not one (from 1 to INT32_MAX - 1, with a definition).
Item read_item(const cJSON* x);

}  // namespace hotel::inventory
