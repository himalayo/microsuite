#include <string>
#include <vector>

#include "hotel/bots/bots.api.hpp"
#include "hotel/bots/composers.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"

namespace hotel::bots_api {

namespace msg = api::bots;

void get_room_bots(Hotel& h, const msg::GetRoomBots& r, api::Answer<msg::Bots> answer) {
    if (!h.rooms.find(r.room_id)) return answer.status(api::Status::NOT_FOUND);
    msg::Bots found;
    for (const Bot* b : h.bots.in_room(r.room_id)) found.bots.push_back({.id = b->id, .name = b->name});
    answer(found);
}

void empty_inventory(Hotel& h, const msg::EmptyInventory& r, api::Answer<msg::Done> answer) {
    if (!h.users.find_by_id(r.user_id)) return answer.status(api::Status::NOT_FOUND);
    for (const Bot* b : h.bots.inventory_of(r.user_id)) h.bots.remove(b->id);
    answer({});
}

void show_inventory(Hotel& h, const msg::ShowInventory& r, api::Answer<msg::Done> answer) {
    User* u = h.users.find_by_id(r.user_id);
    if (!u || !u->online()) return answer.status(api::Status::NOT_FOUND);
    send_to(*u, BotInventoryComposer{h.bots.inventory_of(u->id)});
    answer({});
}

}  // namespace hotel::bots_api
