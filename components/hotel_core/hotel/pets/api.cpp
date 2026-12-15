#include <vector>

#include "hotel/api/services.hpp"
#include "hotel/hotel.hpp"
#include "hotel/pets/composers.hpp"

namespace hotel::pets_api {

void serve(Hotel& h, const api::Reply& reply, const hotel_pets_Request& request) {
    const auto& c = request.call;
    switch (request.which_call) {
        case hotel_pets_Request_empty_inventory_tag: {
            if (!h.users.find_by_id(c.empty_inventory.user_id)) return reply.status(hotel_api_Status_NOT_FOUND);
            for (const Pet* p : h.pets.store.inventory_of(c.empty_inventory.user_id)) h.pets.store.remove(p->id);
            return reply.status(hotel_api_Status_OK);
        }
        case hotel_pets_Request_show_inventory_tag: {
            User* u = h.users.find_by_id(c.show_inventory.user_id);
            if (!u || !u->online()) return reply.status(hotel_api_Status_NOT_FOUND);
            std::vector<const Pet*> pets;
            for (const Pet* p : h.pets.store.inventory_of(u->id)) pets.push_back(p);
            send_to(*u, PetsInventoryComposer{std::move(pets)});
            return reply.status(hotel_api_Status_OK);
        }
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::pets_api
