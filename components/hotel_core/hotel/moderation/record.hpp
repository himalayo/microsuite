// What moderation saves (hotel/persist): a ticket's record in the tickets hash, and its part of each user's record (their sanctions,
// a ban, calls for help), which listen_user_moderation_records has written and read with the user.
#pragma once

struct cJSON;

namespace hotel {

struct Hotel;
struct Ticket;

void ticket_to_record(const Ticket& t, cJSON* record);
// Fills in a ticket just restored into the store. A ticket picked by someone is open again unless they are still a user.
void ticket_from_record(const Hotel& h, const cJSON* record, Ticket& t);

void listen_user_moderation_records(Hotel& h);

}  // namespace hotel
