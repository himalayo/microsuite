#include <vector>

#include "hotel/api/services.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/users/furniture.hpp"

namespace hotel::inventory_api {

namespace {

// The user, online, given to what is sent them; NOT_FOUND when they are not.
template <typename F>
void to_online(Hotel& h, const api::Reply& reply, int32_t user_id, F f) {
    User* u = h.users.find_by_id(user_id);
    if (!u || !u->online()) return reply.status(hotel_api_Status_NOT_FOUND);
    f(*u);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_inventory_Request& request) {
    const auto& c = request.call;
    switch (request.which_call) {
        case hotel_inventory_Request_empty_items_tag: {
            User* u = h.users.find_by_id(c.empty_items.user_id);
            if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
            std::vector<int32_t> ids;
            for (const inventory::Item& item : u->inventory.items.items()) ids.push_back(item.id);
            for (const int32_t id : ids) u->inventory.items.remove(id);
            u->mark_saved();
            return reply.status(hotel_api_Status_OK);
        }
        case hotel_inventory_Request_show_items_tag: {
            User* of = h.users.find_by_id(c.show_items.of_user);
            if (!of) return reply.status(hotel_api_Status_NOT_FOUND);
            return to_online(h, reply, c.show_items.to_user, [&](User& to) {
                // As Arcturus, an empty inventory: fragment -1 of 1. Another user's furniture, which takes its definitions: not yet.
                if (of->inventory.items.size() == 0) send_to(to, InventoryItemsComposer{1, -1, {}});
                else if (&to == of) send_inventory_items(h, to);
                else return reply.status(hotel_api_Status_REFUSED);
                reply.status(hotel_api_Status_OK);
            });
        }
        case hotel_inventory_Request_refresh_tag:
            return to_online(h, reply, c.refresh.user_id, [&](User& u) {
                send_to(u, InventoryRefreshComposer{});
                reply.status(hotel_api_Status_OK);
            });
        case hotel_inventory_Request_notify_new_tag:
            return to_online(h, reply, c.notify_new.user_id, [&](User& u) {
                const std::span<const int32_t> ids(c.notify_new.item_ids, c.notify_new.item_ids_count);
                send_to(u, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, ids});
                reply.status(hotel_api_Status_OK);
            });
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::inventory_api
