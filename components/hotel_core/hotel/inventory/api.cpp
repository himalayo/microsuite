#include <span>
#include <string>
#include <vector>

#include "hotel/api/services.hpp"
#include "hotel/hotel.hpp"
#include "hotel/common/settings.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/users/composers.hpp"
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

// Arcturus's addBadge: unless they have it, added; one online is sent it (AddUserBadge), shown it as new, and told in a bubble once
// its text is read.
void give_badge(Hotel& h, const api::Reply& reply, const hotel_inventory_GiveBadge& r) {
    User* u = h.users.find_by_id(r.user_id);
    const std::string code = r.code ? r.code : "";
    if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
    if (code.empty()) return reply.status(hotel_api_Status_BAD_REQUEST);
    const bool given = !u->inventory.badges.find(code);
    if (given) {
        const inventory::Badge& b = u->inventory.badges.add(code);
        if (u->online()) {
            send_to(*u, AddUserBadgeComposer{b});
            const int32_t id = b.id;
            send_to(*u, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_BADGE, std::span<const int32_t>(&id, 1)});
            with_texts(h, *u, {"commands.generic.cmd_badge.received"}, [code](Hotel&, User& u, const Settings& t) {
                const std::string image = "${image.library.url}album1584/" + code + ".gif";
                const BubbleAlertComposer::Value values[] = {
                    {"display", "BUBBLE"}, {"image", image}, {"message", t.str("commands.generic.cmd_badge.received", "")}};
                send_to(u, BubbleAlertComposer{"received.badge", values});
            });
        }
    }
    hotel_api_Answer a = hotel_api_Answer_init_zero;
    a.which_module = hotel_api_Answer_inventory_tag;
    a.module.inventory.which_result = hotel_inventory_Answer_given_tag;
    a.module.inventory.result.given.given = given;
    reply(a);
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
        case hotel_inventory_Request_give_badge_tag: return give_badge(h, reply, c.give_badge);
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::inventory_api
