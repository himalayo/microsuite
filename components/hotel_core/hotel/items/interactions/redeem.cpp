// Furniture cashed in: credit coins (Arcturus's RedeemItemEvent) and clothing (RedeemClothingEvent).
#include <string>
#include <vector>

#include "hotel/common/java.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/users/clothing.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel::items {

namespace {
const char* TAG = "items";
}  // namespace

using namespace interactions;

bool on_redeem_item(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    ItemInRoom at = item_in_room(u, id);
    if (!at.item || at.item->owner_id != u.id || !at.item->on_floor()) return true;
    const std::string& name = at.item->definition->name();
    if (!(name.starts_with("CF_") || name.starts_with("CFC_")) || name.find("_diamond_") != std::string::npos) return true;
    const auto parts = java::split(name, '_');
    int32_t credits = 0;
    if (parts.size() < 2 || !java::parse_int(parts[1], credits) || credits < 1) return true;
    Room& room = *at.room;
    const RoomItem item = take_item(h, room, id);
    send_room(room, FloorItemRemovedComposer{item});
    update_tiles(room, Tiles{{item.x, item.y}});  // the tile under it, told once
    u.set_credits(u.credits() + credits);
    send_to(u, UserCreditsComposer{u});
    return true;
}

bool on_redeem_clothing(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    if (!c.user->room || !has_rights(*c.user->room, *c.user)) return true;
    User& u = *c.user;
    ItemInRoom at = item_of(u, id, clothing());
    if (!at.item || at.item->owner_id != u.id) return true;
    const int32_t room_id = at.room->id;
    std::vector<core::redis::Command> commands;
    commands.push_back({"HGET", "clothing:by_name", at.item->definition->name()});
    const bool queued = query_for(h, u, std::move(commands), [id, room_id](Hotel& h, User& u, core::redis::Result& res) {
        if (!res.ok || res.replies.empty() || !res.replies[0].is_bulk()) return;  // no catalog_clothing row: Arcturus logs it
        int32_t clothing_id = 0;
        if (!java::parse_int(res.replies[0].str, clothing_id)) return;
        if (!u.room || u.room->id != room_id) return;
        Room& room = *u.room;
        RoomItem* item = find_item(room, id);
        if (!item || item->owner_id != u.id) return;
        if (u.inventory.wardrobe.owns(clothing_id)) {
            send_to(u, BubbleAlertComposer{"figureset.already.redeemed", ""});
            return;
        }
        const RoomItem gone = take_item(h, room, id);
        update_tiles(room, Tiles{{gone.x, gone.y}});
        send_room(room, FloorItemRemovedComposer{gone, true});
        u.inventory.wardrobe.add_clothing(clothing_id);
        u.mark_saved();
        send_user_clothes(h, u);
        send_to(u, BubbleAlertComposer{"figureset.redeemed.success", ""});
    });
    if (!queued) LOGW(TAG, "Redis queue full: user %ld's clothing %ld not redeemed", long(u.id), long(id));
    return true;
}

}  // namespace hotel::items
