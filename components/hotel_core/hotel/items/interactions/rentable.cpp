// Rentable spaces (Arcturus's InteractionRentableSpace): extradata "renter:end", rented while the end is to come.
#include <cstdint>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/common/java.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/users/users.hpp"

namespace hotel::items::interactions {

namespace {

using java::parse_int;

struct Rent {
    int32_t renter = 0, end = 0;
    bool rented() const { return int64_t(end) > int64_t(core::unix_now_s()); }
};
Rent rent_of(std::string_view extradata) {
    Rent rent;
    const auto bits = java::split(extradata, ':');
    if (bits.size() == 2 && parse_int(bits[0], rent.renter)) parse_int(bits[1], rent.end);
    return rent;
}

class RentableSpace : public Flagged {
public:
    RentableSpace() : Flagged({.steps_on_click = false}) {}
    // A map: the renter's id, while rented.
    void write_data(Writer& w, std::string_view extradata, int32_t limited) const override {
        const Rent rent = rent_of(extradata);
        w.i32(1 + limited);
        if (rent.rented()) w.i32(1).str("renterId").str(std::to_string(rent.renter));
        else w.i32(0);
    }
};

// Arcturus's rentCost: 10 credits a tile, from the hblooza_spacerent<w>x<l> name; 1337 otherwise.
int32_t rent_cost(const RoomItem& item) {
    std::string name = item.definition->name();
    if (const size_t p = name.find("hblooza_spacerent"); p != std::string::npos) name.erase(p, 17);
    const auto bits = java::split(name, 'x');
    int32_t x = 0, y = 0;
    if (bits.size() == 2 && parse_int(bits[0], x) && parse_int(bits[1], y)) return 10 * x * y;
    return 1337;
}

// [bool rented][int32 error][int32 renter][str renter name][int32 seconds left][int32 price]: Arcturus's RentableSpaceInfoComposer.
class RentableSpaceInfoComposer : public Composer {
public:
    RentableSpaceInfoComposer(const RoomItem& item, std::string renter_name, int32_t error)
        : Composer(packets::out::RENTABLE_SPACE_INFO), item_(item), renter_name_(std::move(renter_name)), error_(error) {}
protected:
    void body(Writer& w) const override {
        const Rent rent = rent_of(item_.extradata);
        w.boolean(rent.rented()).i32(error_).i32(rent.renter).str(renter_name_).i32(int32_t(rent.end - core::unix_now_s()));
        w.i32(rent_cost(item_));
    }
private:
    const RoomItem& item_;
    std::string renter_name_;
    int32_t error_;
};

// Arcturus writes "0:0" for a space with no data as it first sends it.
void on_shown(Hotel& h, const FurnitureShown& e) {
    for (RoomItem& item : e.room.items) {
        if (!is(item, rentable_space()) || !item.on_floor() || !item.extradata.empty()) continue;
        item.extradata = "0:0";
        h.rooms.changed(e.room);
    }
}

}  // namespace

const Interaction& rentable_space() {
    static const RentableSpace r;
    return r;
}

void listen_rentable(RoomEvents& events) { events.listen<FurnitureShown>(on_shown); }

}  // namespace hotel::items::interactions

namespace hotel::items {

using namespace interactions;

bool on_rent_space(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    ItemInRoom at = item_of(u, id, rentable_space());
    if (!at.item) return true;
    // Arcturus's rent: refused when rented, when the user rents another, without the credits, or without Habbo Club: always.
    update_item(*at.room, *at.item);
    const Rent rent = rent_of(at.item->extradata);
    int32_t error = 203;  // CANT_RENT_NO_HABBO_CLUB
    if (rent.rented() && rent.renter != u.id) error = 100;  // SPACE_ALREADY_RENTED
    std::string name = "Unknown";
    if (rent.rented()) {
        if (const User* renter = h.users.find_by_id(rent.renter)) name = renter->username();
    }
    send_to(u, RentableSpaceInfoComposer{*at.item, name, error});
    return true;
}

bool on_rent_space_cancel(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    if (!c.user->room || !is_room_owner(*c.user->room, *c.user)) return true;
    ItemInRoom at = item_of(*c.user, id, rentable_space());
    if (!at.item) return true;
    Room& room = *at.room;
    const Rent rent = rent_of(at.item->extradata);
    const ItemRect rect = item_rect(*at.item);
    const double z = at.item->z;
    std::vector<int32_t> theirs;
    for (const RoomItem& i : room.items)
        if (i.id != id && i.on_floor() && i.owner_id == rent.renter && rect.covers(i.x, i.y) && i.z >= z) theirs.push_back(i.id);
    for (const int32_t i : theirs) pick_up(h, room, i);
    RoomItem* item = find_item(room, id);
    if (!item) return true;
    item->extradata = "0:0";
    h.rooms.changed(room);
    update_item(room, *item);
    return true;
}

}  // namespace hotel::items
