// What the pets save (hotel/persist): a pet's record in the pets hash, by its id.
#pragma once

struct cJSON;

namespace hotel {

struct Hotel;
struct Pet;

void pet_to_record(const Pet& p, cJSON* record);
// The pet's id is its restorer's; a room that is gone leaves it in its owner's inventory.
void pet_from_record(const Hotel& h, const cJSON* record, Pet& p);

}  // namespace hotel
