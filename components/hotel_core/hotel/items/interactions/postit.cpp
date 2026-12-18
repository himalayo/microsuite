// Stickies (Arcturus's InteractionPostIt): wall items put up by a packet of their own, their extradata "colour text"; and the sticky
// pole, which lets anyone in the room put one up for its owner.
#include <algorithm>
#include <ctime>
#include <string>
#include <string_view>
#include <utility>

#include "core/clock.hpp"
#include "hotel/common/java.hpp"
#include "hotel/common/text.hpp"
#include "hotel/users/furniture.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/users/users.hpp"

namespace hotel::items::interactions {

namespace {

constexpr size_t MAX_STICKIES = 200;       // Arcturus's hotel.room.stickies.max
constexpr size_t POSTIT_CHAR_LIMIT = 366;  // Arcturus's postit.charlimit
constexpr std::string_view YELLOW = "FFFF33";
constexpr std::string_view NOT_YELLOW[] = {"9CCEFF", "9CFF9C", "FF9CFF"};  // PostItColor's first three: blue, green, pink
constexpr std::string_view COLOURS[] = {"9CCEFF", "FF9CFF", "9CFF9C", "FFFF33"};

class PostIt : public Flagged {
public:
    PostIt() : Flagged({.usage_two = true, .steps_on_click = false, .can_pick_up = false, .placeable = false}) {}
    // Its colour only: the text is asked for (PostItData).
    std::string_view wall_data(const RoomItem& item) const override {
        const std::string_view data = item.extradata;
        return data.substr(0, data.find(' '));
    }
};

// [str id][str colour and text]: Arcturus's PostItDataComposer.
class PostItDataComposer : public Composer {
public:
    explicit PostItDataComposer(const RoomItem& item) : Composer(packets::out::POSTIT_DATA), item_(item) {}
protected:
    void body(Writer& w) const override { w.str(std::to_string(item_.id)).str(item_.extradata); }
private:
    const RoomItem& item_;
};

bool has_sticky_pole(const Room& room) {
    return std::ranges::any_of(room.items, [](const RoomItem& i) { return i.definition && i.definition->interaction() == "sticky_pole"; });
}

void place_postit(Hotel& h, UserRef ref, int32_t item_id, const std::string& position, const Definition& def) {
    User* u = h.users.find(ref);
    if (!u || !u->room || &def->interaction_traits() != &postit()) return;
    Room& room = *u->room;
    const inventory::Item* from = u->inventory.items.find(item_id);
    if (!from || from->definition_id != def->id()) return;
    const size_t stickies = size_t(std::ranges::count_if(room.items, [](const RoomItem& i) { return is(i, postit()); }));
    if (stickies >= MAX_STICKIES) return bubble(*u, furni_error::MAX_STICKIES);
    if (room.items.size() >= core::MAX_ROOM_ITEMS) return bubble(*u, furni_error::MAX_ITEMS);
    const RoomItem* placed =
        put_on_wall(h, room,
                    RoomItem{.id = from->id, .owner_id = u->id, .definition_id = from->definition_id, .definition = def,
                             .wall_position = position, .extradata = std::string(YELLOW), .limited_number = from->limited_number,
                             .limited_stack = from->limited_stack},
                    u->username());
    if (!placed) return;
    send_to(*u, InventoryItemRemovedComposer{item_id});
    u->inventory.items.remove(item_id);
    u->mark_saved();
    h.rooms.events.publish(h, StickyPlaced{room, *u});
}

// Arcturus's hotel.room.stickypole.prefix, "%timestamp%, %username%:\r": the day (LocalDate) and who wrote it.
std::string sticky_pole_prefix(std::string_view username) {
    const std::time_t now = std::time_t(core::unix_now_s());
    std::tm local{};
    localtime_r(&now, &local);
    char day[16];
    std::strftime(day, sizeof day, "%Y-%m-%d", &local);
    return std::string(day) + ", " + std::string(username) + ":\r";
}

}  // namespace

const Interaction& postit() {
    static const PostIt p;
    return p;
}

}  // namespace hotel::items::interactions

namespace hotel::items {

using namespace interactions;

bool on_postit_place(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    std::string position(r.str());
    if (!r.ok()) return false;
    if (!c.user->room || position.size() > MAX_WALL_POSITION) return true;  // as any wall item's
    User& u = *c.user;
    if (!has_rights(*u.room, u) && !has_sticky_pole(*u.room)) return true;
    const inventory::Item* item = u.inventory.items.find(id);
    if (!item) return true;
    with_definition(h, u, item->definition_id, "sticky", [&h, ref = u.ref(), id, position = std::move(position)](const Definition& def) {
        place_postit(h, ref, id, position, def);
    });
    return true;
}

bool on_postit_request_data(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    ItemInRoom at = item_of(*c.user, id, postit());
    if (!at.item) return true;
    if (at.item->extradata.size() < 6) {  // Arcturus mends it as it sends it
        at.item->extradata = std::string(YELLOW);
        h.rooms.changed(*at.room);
    }
    send_to(*c.user, PostItDataComposer{*at.item});
    return true;
}

bool on_postit_save_data(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    std::string colour(r.str());
    std::string text(r.str());
    if (!r.ok()) return false;
    std::erase(text, '\t');
    if (text.size() > POSTIT_CHAR_LIMIT) return true;  // Arcturus reports a scripter
    if (std::ranges::find(COLOURS, colour) == std::end(COLOURS)) return true;
    User& u = *c.user;
    ItemInRoom at = item_of(u, id, postit());
    if (!at.item) return true;
    RoomItem& item = *at.item;
    if (!text::iequals(colour, YELLOW) && !has_rights(*at.room, u)) {
        // Without rights, only adding to the end of what is written (Arcturus's check, as it is).
        const std::string first = java::split(item.extradata, ' ')[0];
        std::string rest = item.extradata;
        for (size_t p; !first.empty() && (p = rest.find(first)) != std::string::npos;) rest.erase(p, first.size());
        if (!text.starts_with(rest)) return true;
    } else if (!has_rights(*at.room, u)) {
        return true;
    }
    item.extradata = colour + " " + text;
    h.rooms.changed(*at.room);
    update_item(*at.room, item);
    return true;
}

bool on_postit_delete(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    ItemInRoom at = item_in_room(u, id);
    if (!at.item || !(is(*at.item, postit()) || at.item->definition->interaction() == "external_image")) return true;
    if (at.item->owner_id != u.id && u.rank().any_room_owner != Access::Yes) return true;
    const RoomItem item = take_item(h, *at.room, id);
    send_room(*at.room, WallItemRemovedComposer{item});
    return true;
}

bool on_postit_sticky_pole_save(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    r.str();  // its location
    std::string colour(r.str());
    if (!r.ok()) return false;
    if (id == -1234) return true;  // Arcturus's multi-command, for cmd_multi; never here
    std::string text(r.str());
    if (!r.ok()) return false;
    std::erase(text, '\t');
    if (text.size() > POSTIT_CHAR_LIMIT) return true;
    if (std::ranges::none_of(COLOURS, [&colour](std::string_view c) { return text::iequals(c, colour); })) return true;
    User& u = *c.user;
    // Only a sticky of theirs, in a room with a sticky pole, checked as the sticky's own save does. Arcturus takes any item of theirs
    // in the room: its state, any text, and the item handed to the room's owner. A gift's state is what is inside it, so writing one
    // there and opening it made any furniture out of nothing; a teleport's or a trophy's could be forged as well.
    ItemInRoom at = item_of(u, id, postit());
    if (!at.item || at.item->owner_id != u.id || !has_sticky_pole(*at.room)) return true;
    if (text::iequals(colour, YELLOW)) colour = NOT_YELLOW[size_t(random_below(3))];
    at.item->owner_id = at.room->owner_id;
    at.item->extradata = colour + " " + sticky_pole_prefix(u.username()) + text;
    h.rooms.changed(*at.room);
    update_item(*at.room, *at.item);
    return true;
}

}  // namespace hotel::items
