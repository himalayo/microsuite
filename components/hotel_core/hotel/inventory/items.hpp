// The furniture a user has in their inventory: Arcturus's ItemsComponent, the rows of its items table with room_id 0. Kept in RAM
// and saved with the user (hotel/persist). An item is an instance of a furniture definition (hotel/items/definitions.hpp), which
// it names by id only: the definition is fetched from Redis when the inventory is shown, so the board keeps none for items nobody
// is looking at. Every change goes through here, which marks the user changed::SAVED.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/config.hpp"

namespace hotel {
struct User;
}  // namespace hotel

namespace hotel::inventory {

struct Item {
    int32_t id = 0;             // unique in the hotel, from 1
    int32_t definition_id = 0;  // the items_base row: furni:<id> in Redis
    std::string extradata = "0";  // the item's state, as Arcturus: "0" when the database has it empty
    // A limited edition: number limited_number of the limited_stack made (Arcturus's limited_data, "sells:stack"). Not limited
    // when limited_stack is 0.
    int32_t limited_number = 0;
    int32_t limited_stack = 0;
    // Just out of a gift, shown by its negated id until it is placed (Arcturus's isFromGift). Not saved.
    bool from_gift = false;

    bool limited() const { return limited_stack > 0; }
};

class ItemsComponent {
public:
    static constexpr size_t MAX_EXTRADATA = 1024;  // longer is cut: an inventory packet holds many items (a gift's is its contents)

    explicit ItemsComponent(User& owner) : owner_(owner) {}

    // The item with this id, or nullptr; a negated id is the same item (Arcturus's getHabboItem: one just out of a gift is shown by
    // its negated id). Valid until the next item is added or removed.
    const Item* find(int32_t id) const;

    // A new item with the next free id; nullptr when the inventory already has core::MAX_INVENTORY_ITEMS (or the hotel has run out
    // of ids). An empty extradata is "0", as Arcturus has it. Valid until the next item is added or removed.
    const Item* add(int32_t definition_id, std::string extradata = "", int32_t limited_number = 0, int32_t limited_stack = 0);
    // False when the user has no such item (by its id or its negated id).
    bool remove(int32_t id);
    // The item is shown by its negated id until it is placed: it has just come out of a gift.
    void mark_from_gift(int32_t id);

    // In the order they were added.
    std::span<const Item> items() const { return items_; }
    size_t size() const { return items_.size(); }
    bool full() const { return items_.size() >= core::MAX_INVENTORY_ITEMS; }

    // A saved item (hotel/persist), with its id: later ids come after it. False, and nothing kept, when the inventory is full (unless
    // over_limit), already has an item with that id, or the id is not from 1 to INT32_MAX - 1. Marks nothing.
    bool restore(Item item, bool over_limit = false);
    // An item that changes hands whole, with its id (a trade), as restore, but the user is marked to be saved: what they now have
    // is in their next record. over_limit for one of their own coming back (an offer taken back), which the limit counted already.
    bool receive(Item item, bool over_limit = false);
    // Every item's text wiped (core/wipe.hpp), as its user is removed: what they wrote on their furniture.
    void wipe();
    // An id in use elsewhere (an item placed in a room, hotel/persist): new items get later ones.
    static void reserve_id(int32_t id) {
        if (id >= next_id_ && id < INT32_MAX) next_id_ = id + 1;
    }
    // The id the next new item gets: one hotel-wide sequence, saved so an item's id is never reused (hotel/persist).
    static int32_t next_id() { return next_id_; }
    // An id for a new item that is not in an inventory (made straight into a room); 0 when they have run out.
    static int32_t take_id() { return next_id_ == INT32_MAX ? 0 : next_id_++; }

private:
    inline static int32_t next_id_ = 1;  // game thread only
    User& owner_;
    std::vector<Item> items_;
};

}  // namespace hotel::inventory
