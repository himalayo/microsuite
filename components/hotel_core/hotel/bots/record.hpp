// What the bots save (hotel/persist): a bot's record in the bots hash, by its id.
#pragma once

struct cJSON;

namespace hotel {

struct Hotel;
struct Bot;

void bot_to_record(const Bot& b, cJSON* record);
// The bot's id is its restorer's; a room that is gone leaves it in its owner's inventory.
void bot_from_record(const Hotel& h, const cJSON* record, Bot& b);

}  // namespace hotel
