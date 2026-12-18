// Furniture whose data is more than a state: background toners, mannequins, football gates, room ads, love locks and clothing (each
// its own serializeExtradata); and wallpaper, floors and landscapes, which go onto the room rather than into it.
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "hotel/common/java.hpp"
#include "hotel/common/text.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel::items::interactions {

namespace {

using java::parse_int;
using java::split;

// The data kinds of Arcturus's serializeExtradata, as the client reads them.
constexpr int32_t MAP_DATA = 1, STRING_ARRAY = 2, INT_ARRAY = 5;

// "hue:saturation:brightness" after the on/off state.
class BackgroundToner : public Flagged {
public:
    BackgroundToner() : Flagged({.usable = Usable::Always, .steps_on_click = false}) {}
    void write_data(Writer& w, std::string_view extradata, int32_t limited) const override {
        const auto bits = split(extradata, ':');
        int32_t colours[4] = {0, 126, 126, 126};
        if (bits.size() == 4)
            for (size_t i = 0; i < 4; i++) parse_int(bits[i], colours[i]);
        w.i32(INT_ARRAY + limited).i32(4);
        for (const int32_t c : colours) w.i32(c);
    }
};

// "gender:figure:outfit name".
class Mannequin : public Flagged {
public:
    Mannequin() : Flagged({.steps_on_click = false}) {}
    void write_data(Writer& w, std::string_view extradata, int32_t limited) const override {
        const auto bits = split(extradata, ':');
        w.i32(MAP_DATA + limited).i32(3);
        if (bits.size() >= 2)
            w.str("GENDER").str(text::lowered(bits[0])).str("FIGURE").str(bits[1]).str("OUTFIT_NAME").str(bits.size() >= 3 ? bits[2] : "");
        else
            w.str("GENDER").str("m").str("FIGURE").str("").str("OUTFIT_NAME").str("My Look");
    }
};

// "male look;female look".
class FootballGate : public Flagged {
public:
    FootballGate() : Flagged({.steps_on_click = false}) {}
    void write_data(Writer& w, std::string_view extradata, int32_t limited) const override {
        const auto bits = split(extradata, ';');
        w.i32(limited).str((bits.size() > 0 ? bits[0] : "") + "," + (bits.size() > 1 ? bits[1] : ""));
    }
};

// InteractionRoomAds: its defaults, then key=value pairs from the extradata, split by ';'.
std::vector<std::pair<std::string, std::string>> ad_values(std::string_view extradata) {
    std::vector<std::pair<std::string, std::string>> values = {
        {"clickUrl", ""}, {"imageUrl", ""}, {"offsetX", "0"}, {"offsetY", "0"}, {"offsetZ", "0"}};
    for (const std::string& pair : split(extradata, ';')) {
        const auto kv = split(pair, '=');
        if (kv.size() != 2) continue;
        auto it = std::ranges::find_if(values, [&](const auto& v) { return v.first == kv[0]; });
        if (it != values.end()) it->second = kv[1];
        else values.emplace_back(kv[0], kv[1]);
    }
    return values;
}

class RoomAds : public Flagged {
public:
    RoomAds() : Flagged({.steps_on_click = false}) {}
    void write_data(Writer& w, std::string_view extradata, int32_t limited) const override {
        const auto values = ad_values(extradata);
        w.i32(MAP_DATA + limited).i32(int32_t(values.size()));
        for (const auto& [k, v] : values) w.str(k).str(v);
    }
};

// Tab-separated: locked or not, then the two names, their looks and the date.
class LoveLock : public Flagged {
public:
    LoveLock() : Flagged({.steps_on_click = false}) {}
    void write_data(Writer& w, std::string_view extradata, int32_t limited) const override {
        const auto bits = split(extradata, '\t');
        w.i32(STRING_ARRAY + limited).i32(6);
        if (bits.size() == 6) {
            w.str("1");
            for (size_t i = 1; i < 6; i++) w.str(bits[i]);
        } else {
            w.str("0");
            for (int i = 0; i < 5; i++) w.str("");
        }
    }
};

class Clothing : public Flagged {
public:
    Clothing() : Flagged({.steps_on_click = false}) {}
    void write_data(Writer& w, std::string_view, int32_t limited) const override { w.i32(STRING_ARRAY + limited).i32(1).str(""); }
};

// Arcturus writes some items' data back as it first sends them, when it was not what they expect.
void on_shown(Hotel& h, const FurnitureShown& e) {
    for (RoomItem& item : e.room.items) {
        if (!item.definition || !item.on_floor()) continue;
        if (is(item, background_toner()) && split(item.extradata, ':').size() != 4) item.extradata = "0:126:126:126";
        else if (is(item, mannequin()) && split(item.extradata, ':').size() < 2) item.extradata = "m: :My look";
        else continue;
        h.rooms.changed(e.room);
    }
}

// The item, with the room, for the room's owner.
ItemInRoom owners_item(User& u, int32_t id, const Interaction* kind) {
    if (!u.room || !is_room_owner(*u.room, u)) return {};
    ItemInRoom at = item_in_room(u, id);
    if (at.item && kind && !is(*at.item, *kind)) return {};
    return at;
}

void changed(Hotel& h, const ItemInRoom& at) {
    h.rooms.changed(*at.room);
    update_item(*at.room, *at.item);
}

void place_paint(Hotel& h, UserRef ref, int32_t item_id, const Definition& def) {
    User* u = h.users.find(ref);
    if (!u || !u->room) return;
    Room& room = *u->room;
    const inventory::Item* item = u->inventory.items.find(item_id);
    if (!item || item->definition_id != def->id()) return;
    const std::string& name = def->name();
    const std::string extradata = item->extradata;
    if (name == "floor") room.paper_floor = extradata;
    else if (name == "wallpaper") room.paper_wall = extradata;
    else if (name == "landscape") room.paper_landscape = extradata;
    else return;
    h.rooms.events.publish(h, RoomPainted{room, *u, name});
    u->inventory.items.remove(item_id);
    u->mark_saved();
    h.rooms.changed(room);
    send_room(room, RoomPaintComposer{name, extradata});
    send_to(*u, InventoryItemRemovedComposer{item_id});
}

}  // namespace

const Interaction& background_toner() {
    static const BackgroundToner i;
    return i;
}
const Interaction& mannequin() {
    static const Mannequin i;
    return i;
}
const Interaction& football_gate() {
    static const FootballGate i;
    return i;
}
const Interaction& room_ads() {
    static const RoomAds i;
    return i;
}
const Interaction& love_lock() {
    static const LoveLock i;
    return i;
}
const Interaction& clothing() {
    static const Clothing i;
    return i;
}

void listen_decor(RoomEvents& events) { events.listen<FurnitureShown>(on_shown); }

}  // namespace hotel::items::interactions

namespace hotel::items {

using namespace interactions;

bool on_room_background(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t hue = r.i32(), saturation = r.i32(), brightness = r.i32();
    if (!r.ok()) return false;
    if (!c.user->room) return true;
    User& u = *c.user;
    if (!has_rights(*u.room, u) && u.rank().place_furni != Access::Yes) return true;
    // A toner only: written into any other item, it took that item's state (a gift's contents, a teleport's pair) with it.
    ItemInRoom at = item_of(u, id, background_toner());
    if (!at.item) return true;
    at.item->extradata = split(at.item->extradata, ':')[0] + ":" + std::to_string(hue % 256) + ":" +
                         std::to_string(saturation % 256) + ":" + std::to_string(brightness % 256);
    changed(h, at);
    return true;
}

bool on_mannequin_save_look(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    ItemInRoom at = owners_item(u, id, &mannequin());  // a mannequin only, as the toner above
    if (!at.item) return true;
    // The look without the head: no part whose text has hr, hd, he, ea, ha or fa in it.
    std::string look;
    for (const std::string& part : split(u.look(), '.')) {
        bool head = false;
        for (const char* k : {"hr", "hd", "he", "ea", "ha", "fa"}) head = head || part.find(k) != std::string::npos;
        if (head) continue;
        look += part + ".";
    }
    if (!look.empty()) look.pop_back();
    const auto data = split(at.item->extradata, ':');
    at.item->extradata = text::lowered(u.gender()) + ":" + look + ":" + (data.size() == 3 ? data[2] : std::string(u.username()) + "'s look.");
    changed(h, at);
    return true;
}

bool on_mannequin_save_name(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    std::string name(r.str());
    if (!r.ok()) return false;
    User& u = *c.user;
    ItemInRoom at = owners_item(u, id, &mannequin());  // a mannequin only, as the toner above
    if (!at.item) return true;
    if (name.size() < 3 || name.size() > 15) name = "My look";  // Arcturus's hotel.mannequin.name.default
    const auto data = split(at.item->extradata, ':');
    at.item->extradata = text::uppered(u.gender()) + ":" + (data.size() == 3 ? data[1] : u.look()) + ":" + name;
    changed(h, at);
    return true;
}

bool on_football_gate_save_look(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const std::string gender(r.str());
    const std::string look(r.str());
    if (!r.ok()) return false;
    if (!c.user->room || c.user->room->owner_id != c.user->id) return true;
    ItemInRoom at = item_of(*c.user, id, football_gate());
    if (!at.item) return true;
    const auto bits = split(at.item->extradata, ';');
    std::string m = bits.size() > 0 ? bits[0] : "", f = bits.size() > 1 ? bits[1] : "";
    (text::lowered(gender) == "f" ? f : m) = look;
    at.item->extradata = m + ";" + f;
    changed(h, at);
    return true;
}

bool on_advertising_save(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    ItemInRoom at = item_for_rights(u, id, &room_ads());
    if (!at.item) return true;
    if (u.rank().ads_background != Access::Yes) {
        send_to(u, GenericAlertComposer{"You have no permission to modify room ads!"});  // hotel.error.roomads.nopermission
        return true;
    }
    auto values = ad_values(at.item->extradata);
    const int32_t n = r.i32();
    for (int32_t i = 0; i < n / 2 && r.ok(); i++) {
        std::string key(r.str());
        std::string value(r.str());
        for (size_t p; (p = value.find("https://")) != std::string::npos;) value.replace(p, 8, "http://");  // camera.use.https off
        auto it = std::ranges::find_if(values, [&](const auto& v) { return v.first == key; });
        if (it != values.end()) it->second = std::move(value);
        else values.emplace_back(std::move(key), std::move(value));
    }
    if (!r.ok()) return false;
    std::string extradata;
    for (const auto& [k, v] : values) extradata += (extradata.empty() ? "" : ";") + k + "=" + v;
    // Each save adds its keys to the ones there, so without a cap saves would grow the item, and the room's record with it, until
    // it was past what a load reads (Arcturus has its database column's).
    if (extradata.size() > inventory::ItemsComponent::MAX_EXTRADATA) return true;
    at.item->extradata = std::move(extradata);
    changed(h, at);
    return true;
}

bool on_place_paint(Hotel& h, Connection& c, Reader& r) {
    if (!c.user->room) return true;
    User& u = *c.user;
    if (!has_rights(*u.room, u) && u.rank().place_furni != Access::Yes) return true;
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const inventory::Item* item = u.inventory.items.find(id);
    if (!item) {
        send_to(u, InventoryItemRemovedComposer{id});
        return true;
    }
    with_definition(h, u, item->definition_id, "paint", [&h, ref = u.ref(), id](const Definition& def) { place_paint(h, ref, id, def); });
    return true;
}

}  // namespace hotel::items
