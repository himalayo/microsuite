#include <string>
#include <vector>

#include "hotel/api/services.hpp"
#include "hotel/bots/composers.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"

namespace hotel::bots_api {

void serve(Hotel& h, const api::Reply& reply, const hotel_bots_Request& request) {
    const auto& c = request.call;
    switch (request.which_call) {
        case hotel_bots_Request_get_room_bots_tag: {
            if (!h.rooms.find(c.get_room_bots.room_id)) return reply.status(hotel_api_Status_NOT_FOUND);
            std::vector<hotel_bots_Bot> bots;
            for (const Bot* b : h.bots.in_room(c.get_room_bots.room_id))
                bots.push_back({.id = b->id, .name = const_cast<char*>(b->name.c_str())});
            hotel_api_Answer a = hotel_api_Answer_init_zero;
            a.which_module = hotel_api_Answer_bots_tag;
            a.module.bots.which_result = hotel_bots_Answer_bots_tag;
            a.module.bots.result.bots = {.bots_count = pb_size_t(bots.size()), .bots = bots.data()};
            return reply(a);
        }
        case hotel_bots_Request_empty_inventory_tag: {
            if (!h.users.find_by_id(c.empty_inventory.user_id)) return reply.status(hotel_api_Status_NOT_FOUND);
            for (const Bot* b : h.bots.inventory_of(c.empty_inventory.user_id)) h.bots.remove(b->id);
            return reply.status(hotel_api_Status_OK);
        }
        case hotel_bots_Request_show_inventory_tag: {
            User* u = h.users.find_by_id(c.show_inventory.user_id);
            if (!u || !u->online()) return reply.status(hotel_api_Status_NOT_FOUND);
            send_to(*u, BotInventoryComposer{h.bots.inventory_of(u->id)});
            return reply.status(hotel_api_Status_OK);
        }
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::bots_api
