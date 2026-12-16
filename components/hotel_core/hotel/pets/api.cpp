#include <vector>

#include "hotel/pets/pets.api.hpp"
#include "hotel/hotel.hpp"
#include "hotel/pets/composers.hpp"

namespace hotel::pets_api {

namespace msg = api::pets;

void empty_inventory(Hotel& h, const msg::EmptyInventory& r, api::Answer<msg::Done> answer) {
    if (!h.users.find_by_id(r.user_id)) return answer.status(api::Status::NOT_FOUND);
    for (const Pet* p : h.pets.store.inventory_of(r.user_id)) h.pets.store.remove(p->id);
    answer({});
}

void show_inventory(Hotel& h, const msg::ShowInventory& r, api::Answer<msg::Done> answer) {
    User* u = h.users.find_by_id(r.user_id);
    if (!u || !u->online()) return answer.status(api::Status::NOT_FOUND);
    std::vector<const Pet*> pets;
    for (const Pet* p : h.pets.store.inventory_of(u->id)) pets.push_back(p);
    send_to(*u, PetsInventoryComposer{std::move(pets)});
    answer({});
}

}  // namespace hotel::pets_api
