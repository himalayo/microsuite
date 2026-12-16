#include <span>
#include <string>
#include <vector>

#include "hotel/inventory/inventory.api.hpp"
#include "hotel/hotel.hpp"
#include "hotel/common/settings.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/furniture.hpp"

namespace hotel::inventory_api {

namespace msg = api::inventory;

// The user, online, given to what is sent them; NOT_FOUND when they are not.
template <typename F>
void to_online(Hotel& h, const api::Answer<msg::Done>& answer, int32_t user_id, F f) {
    User* u = h.users.find_by_id(user_id);
    if (!u || !u->online()) return answer.status(api::Status::NOT_FOUND);
    f(*u);
}

void empty_items(Hotel& h, const msg::EmptyItems& r, api::Answer<msg::Done> answer) {
    User* u = h.users.find_by_id(r.user_id);
    if (!u) return answer.status(api::Status::NOT_FOUND);
    std::vector<int32_t> ids;
    for (const inventory::Item& item : u->inventory.items.items()) ids.push_back(item.id);
    for (const int32_t id : ids) u->inventory.items.remove(id);
    u->mark_saved();
    answer({});
}

void show_items(Hotel& h, const msg::ShowItems& r, api::Answer<msg::Done> answer) {
    User* of = h.users.find_by_id(r.of_user);
    if (!of) return answer.status(api::Status::NOT_FOUND);
    to_online(h, answer, r.to_user, [&](User& to) {
        // As Arcturus, an empty inventory: fragment -1 of 1. Another user's furniture, which takes its definitions: not yet.
        if (of->inventory.items.size() == 0) send_to(to, InventoryItemsComposer{1, -1, {}});
        else if (&to == of) send_inventory_items(h, to);
        else return answer.status(api::Status::REFUSED);
        answer({});
    });
}

void refresh(Hotel& h, const msg::Refresh& r, api::Answer<msg::Done> answer) {
    to_online(h, answer, r.user_id, [&](User& u) {
        send_to(u, InventoryRefreshComposer{});
        answer({});
    });
}

void notify_new(Hotel& h, const msg::NotifyNew& r, api::Answer<msg::Done> answer) {
    to_online(h, answer, r.user_id, [&](User& u) {
        send_to(u, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, std::span<const int32_t>(r.item_ids)});
        answer({});
    });
}

// Arcturus's addBadge: unless they have it, added; one online is sent it (AddUserBadge), shown it as new, and told in a bubble once
// its text is read.
void give_badge(Hotel& h, const msg::GiveBadge& r, api::Answer<msg::Given> answer) {
    User* u = h.users.find_by_id(r.user_id);
    const std::string& code = r.code;
    if (!u) return answer.status(api::Status::NOT_FOUND);
    if (code.empty()) return answer.status(api::Status::BAD_REQUEST);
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
    answer({.given = given});
}

}  // namespace hotel::inventory_api
