// The user's furniture as the client sees it: the inventory list (RequestInventoryItems), and new items. The items are the user's
// ItemsComponent (hotel/inventory/items.hpp); their definitions come from Redis (hotel/items/definitions.hpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace hotel {

struct Hotel;
struct User;

// Items in one InventoryItems packet at most, as Arcturus; fewer when they would not fit a packet.
constexpr size_t INVENTORY_ITEMS_PER_FRAGMENT = 1000;

// Where each fragment begins, for items whose packets take about sizes[i] bytes: a fragment ends before the item that would take
// it past budget bytes or max_items items, and has at least one item. One fragment, at 0, when there are none.
std::vector<size_t> fragment_starts(std::span<const size_t> sizes, size_t budget, size_t max_items);

// Sends the user's furniture, in fragments, once Redis has given their definitions, as Arcturus's RequestInventoryItemsEvent. An
// item whose definition Redis does not have is left out (logged); when Redis cannot be reached, or its queue is full, only those
// whose definitions are cached are sent. Nothing is sent when the user has gone offline by then.
void send_inventory_items(Hotel& h, User& user);

// Tells an online user's client of new furniture: AddHabboItem marks the items new, and InventoryRefresh has the client ask for
// the list again.
void notify_new_items(User& user, std::span<const int32_t> item_ids);

}  // namespace hotel
