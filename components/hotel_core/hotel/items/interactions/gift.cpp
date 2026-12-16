// Gifts (Arcturus's InteractionGift, OpenRecycleBoxEvent and OpenGift): what the client sees of one, and opening it. The room's owner
// opens a gift in their room; what is wrapped in it goes to their inventory and the gift goes. A present_wrap explodes first: it shows
// its opened state, gives its items a second later and goes 5 s after that, as Arcturus's tasks are timed; other gifts open and go at
// once. The countdown is the item's ticks, on the room's ticks; a room unloaded meanwhile finishes the opening, nobody told.
//
// Not opened here: recycler prize boxes (the else of OpenRecycleBoxEvent), as the recycler gives none.
#include <string>
#include <vector>

#include "cJSON.h"
#include "hotel/inventory/composers.hpp"
#include "hotel/items/gifts.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/common/record.hpp"
#include "hotel/rooms/pathfinding.hpp"

namespace hotel::items {

// ---- what a gift holds ----

std::string Gift::to_extradata() const {
    using namespace record;
    cJSON* o = cJSON_CreateObject();
    add(o, "color", color);
    add(o, "ribbon", ribbon);
    add_bool(o, "show_sender", show_sender);
    add(o, "message", message);
    add(o, "sender", sender);
    add(o, "look", look);
    if (exploded) add_bool(o, "exploded", true);
    if (opener_id) add(o, "opener", opener_id);
    cJSON* list = cJSON_CreateArray();
    for (const WrappedItem& i : items) {
        cJSON* x = cJSON_CreateObject();
        add(x, "id", i.id);
        add(x, "definition", i.definition_id);
        add(x, "extradata", i.extradata);
        if (i.limited_number) add(x, "limited_number", i.limited_number), add(x, "limited_stack", i.limited_stack);
        cJSON_AddItemToArray(list, x);
    }
    cJSON_AddItemToObject(o, "items", list);
    char* text = cJSON_PrintUnformatted(o);
    std::string out = text ? text : "";
    cJSON_free(text);
    cJSON_Delete(o);
    return out;
}

Gift Gift::from_extradata(std::string_view extradata) {
    using namespace record;
    Gift g;
    cJSON* o = cJSON_ParseWithLength(extradata.data(), extradata.size());
    if (!cJSON_IsObject(o)) {
        cJSON_Delete(o);
        g.message = "Please delete this present. Thanks!";  // InteractionGift.loadData's, for data it cannot read
        return g;
    }
    g.color = int32(o, "color", 0);
    g.ribbon = int32(o, "ribbon", 0);
    g.show_sender = boolean(o, "show_sender", false);
    g.message = string(o, "message");
    g.sender = string(o, "sender");
    g.look = string(o, "look");
    g.exploded = boolean(o, "exploded", false);
    g.opener_id = int32(o, "opener", 0);
    const cJSON* x = nullptr;
    const cJSON* list = item(o, "items");
    cJSON_ArrayForEach(x, list) {
        const int32_t id = int32(x, "id", 0), def = int32(x, "definition", 0);
        if (id > 0 && def > 0)
            g.items.push_back({id, def, string(x, "extradata"), int32(x, "limited_number", 0), int32(x, "limited_stack", 0)});
    }
    cJSON_Delete(o);
    return g;
}

namespace interactions {

namespace {

constexpr int32_t EXPLODE_TICKS = 2;  // a present_wrap gives its items 1 s after it is opened
constexpr int32_t REMOVE_TICKS = 10;  // and goes 5 s after that

class GiftInteraction : public Flagged {
public:
    GiftInteraction() : Flagged({.steps_on_click = false}) {}
    // A map of 6: the card, who sent it when shown, and whether it is exploding. Arcturus writes 1 whether limited or not.
    void write_data(Writer& w, std::string_view extradata, int32_t) const override {
        const Gift g = Gift::from_extradata(extradata);
        w.i32(1).i32(6);
        w.str("EXTRA_PARAM").str("").str("MESSAGE").str(g.message);
        w.str("PURCHASER_NAME").str(g.show_sender ? g.sender : "").str("PURCHASER_FIGURE").str(g.show_sender ? g.look : "");
        w.str("PRODUCT_CODE").str("").str("state").str(g.exploded ? "1" : "0");
    }
    int32_t floor_extra(std::string_view extradata, bool) const override { return Gift::from_extradata(extradata).wrapping(); }
    bool walkable(const RoomItem&) const override { return false; }
};

bool explodes(const RoomItem& item) { return item.definition->name().find("present_wrap") != std::string::npos; }

// [int32 id][str type][int32 id][int32 sprite](category)[int32 1][int32 limited][str data](limited numbers)[bools][int32 -1][bool]
// [int32 -1](floor: [str ""][int32 0]): Arcturus's InventoryUpdateItemComposer, without the int 100 it ends with, which Nitro does not
// read.
class InventoryItemUpdateComposer : public Composer {
public:
    InventoryItemUpdateComposer(const inventory::Item& item, const ItemDefinition& d)
        : Composer(packets::out::INVENTORY_ITEM_UPDATE), item_(item), d_(d) {}
protected:
    void body(Writer& w) const override {
        const char type = char(d_.type());
        w.i32(item_.from_gift ? -item_.id : item_.id).str(std::string_view(&type, 1)).i32(item_.id).i32(d_.sprite_id());
        const std::string& name = d_.name();
        if (name == "landscape") w.i32(4);
        else if (name == "floor") w.i32(3);
        else if (name == "wallpaper") w.i32(2);
        else if (name == "poster") w.i32(6);
        w.i32(1).i32(item_.limited() ? 256 : 0).str(item_.extradata);
        if (item_.limited()) w.i32(item_.limited_number).i32(item_.limited_stack);
        w.boolean(d_.allow_recycle()).boolean(d_.allow_trade()).boolean(!item_.limited() && d_.allow_inventory_stack());
        w.boolean(d_.allow_marketplace()).i32(-1).boolean(false).i32(-1);
        if (d_.type() == FurnitureType::Floor) w.str("").i32(0);
    }
private:
    const inventory::Item& item_;
    const ItemDefinition& d_;
};

// [str type][int32 sprite][str name][int32 id][str type][bool][str text]: Arcturus's PresentItemOpenedComposer, what came out.
class PresentOpenedComposer : public Composer {
public:
    PresentOpenedComposer(const inventory::Item& item, const ItemDefinition& d) : Composer(packets::out::PRESENT_OPENED), item_(item), d_(d) {}
protected:
    void body(Writer& w) const override {
        const char type = char(std::tolower(static_cast<unsigned char>(char(d_.type()))));
        const std::string_view t(&type, 1);
        w.str(t).i32(d_.sprite_id()).str(d_.name()).i32(item_.id).str(t).boolean(false).str("");
    }
private:
    const inventory::Item& item_;
    const ItemDefinition& d_;
};

// The gift out of its room, told to whoever is there.
void remove_gift(Hotel& h, Room& room, int32_t id, bool tell) {
    const RoomItem gone = take_item(h, room, id);
    if (!tell) return;
    if (room.model_data && is_tile(*room.model_data, gone.x, gone.y)) update_tiles(room, Tiles{{gone.x, gone.y}});
    send_room(room, FloorItemRemovedComposer{gone, true});
}

// OpenGift: the items out of the gift into the opener's inventory (an inventory too full keeps the gift shut). The gift is then empty,
// waiting to go. False when it could not open.
bool give_items(Hotel& h, Room& room, RoomItem& item, bool tell) {
    Gift g = Gift::from_extradata(item.extradata);
    User* u = h.users.find_by_id(g.opener_id);
    if (!u || u->inventory.items.size() + g.items.size() > core::MAX_INVENTORY_ITEMS) {
        if (u) LOGW("items", "gift %ld: user %ld's inventory is too full to open it", long(item.id), long(u->id));
        g.exploded = false, g.opener_id = 0;
        item.extradata = g.to_extradata();
        item.ticks = 0;
        h.rooms.changed(room);
        if (tell) update_item(room, item);
        return false;
    }
    std::vector<int32_t> ids;
    for (WrappedItem& w : g.items) {
        const int32_t id = w.id;
        if (u->inventory.items.restore({id, w.definition_id, std::move(w.extradata), w.limited_number, w.limited_stack})) {
            ids.push_back(id);
        } else {
            LOGW("items", "gift %ld: item %ld lost, its id taken", long(item.id), long(id));
        }
    }
    if (!ids.empty()) u->mark_saved();
    g.items.clear();
    item.extradata = g.to_extradata();
    h.rooms.changed(room);
    if (ids.empty() || !u->online() || !tell) return true;
    const int32_t inside = ids.front();
    u->inventory.items.mark_from_gift(inside);
    ids.front() = -inside;
    send_to(*u, InventoryRefreshComposer{});
    send_to(*u, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, ids});
    const int32_t definition_id = u->inventory.items.find(inside)->definition_id;
    h.item_definitions.fetch({definition_id}, [&h, user_id = u->id, inside](bool, std::vector<Definition>& defs) {
        User* u = h.users.find_by_id(user_id);
        const inventory::Item* item = u ? u->inventory.items.find(inside) : nullptr;
        if (!item || defs.empty() || !defs[0]) return;
        send_to(*u, InventoryItemUpdateComposer{*item, *defs[0]});
        send_to(*u, PresentOpenedComposer{*item, *defs[0]});
    });
    return true;
}

// Opens it now: the items out, then the gift goes, at once or 5 s later.
void open_now(Hotel& h, Room& room, RoomItem& item) {
    if (!give_items(h, room, item, true)) return;
    if (explodes(item)) {
        item.ticks = REMOVE_TICKS;
        return;
    }
    remove_gift(h, room, item.id, true);
}

void on_ticked(Hotel& h, const RoomTicked& e) {
    std::vector<int32_t> done;
    for (RoomItem& item : e.room.items) {
        if (item.ticks <= 0 || !is(item, gift()) || --item.ticks > 0) continue;
        if (!Gift::from_extradata(item.extradata).items.empty()) open_now(h, e.room, item);
        else done.push_back(item.id);
    }
    for (int32_t id : done) remove_gift(h, e.room, id, true);
}

// Being opened as the room empties: it opens and goes, though nobody is there to see it.
void on_unloading(Hotel& h, const RoomItemsUnloading& e) {
    std::vector<int32_t> done;
    for (RoomItem& item : e.room.items) {
        if (item.ticks <= 0 || !is(item, gift())) continue;
        const Gift g = Gift::from_extradata(item.extradata);
        if (!g.items.empty() && !give_items(h, e.room, item, false)) continue;
        done.push_back(item.id);
    }
    for (int32_t id : done) remove_gift(h, e.room, id, false);
}

}  // namespace

const Interaction& gift() {
    static const GiftInteraction g;
    return g;
}

void listen_gifts(RoomEvents& events) {
    events.listen<RoomTicked>(on_ticked);
    events.listen<RoomItemsUnloading>(on_unloading);
}

}  // namespace interactions

using namespace interactions;

bool on_open_present(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (!u.room) return true;
    Room& room = *u.room;
    if (room.owner_id != u.id && !allowed(u.rank().any_room_owner, false)) return true;
    RoomItem* item = find_item(room, id);
    if (!item || !is(*item, gift())) return true;
    Gift g = Gift::from_extradata(item->extradata);
    if (g.opener_id) return true;  // already being opened
    g.opener_id = u.id;
    if (explodes(*item)) {
        g.exploded = true;
        item->extradata = g.to_extradata();
        item->ticks = EXPLODE_TICKS;
        h.rooms.changed(room);
        update_item(room, *item);
        return true;
    }
    item->extradata = g.to_extradata();
    open_now(h, room, *item);
    return true;
}

}  // namespace hotel::items
