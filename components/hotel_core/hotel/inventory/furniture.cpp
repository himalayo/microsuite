#include "hotel/inventory/furniture.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>
#include <vector>

#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "furniture";

// What a fragment may take, leaving room for the packet's own fields and the estimate's error.
constexpr size_t FRAGMENT_BUDGET = MAX_OUT_PACKET - 1024;

void send_items(Hotel& h, UserRef ref, bool ok, const std::vector<items::Definition>& definitions) {
    User* usr = h.users.find(ref);
    Connection* c = usr ? connection_of(*usr) : nullptr;
    if (!c) return;
    if (!ok) LOGW(TAG, "Redis unavailable: only the cached definitions for user %ld's inventory", long(usr->id));
    std::unordered_map<int32_t, const items::ItemDefinition*> by_id;
    for (const items::Definition& d : definitions)
        if (d) by_id[d->id()] = d.get();

    std::vector<InventoryEntry> entries;
    for (const inventory::Item& item : usr->inventory.items.items()) {
        const auto it = by_id.find(item.definition_id);
        if (it != by_id.end()) {
            entries.push_back({&item, it->second});
        } else if (ok) {
            // Unknown to Redis, or added since the definitions were asked for: the latter come with the refresh that follows.
            LOGW(TAG, "item %ld of user %ld: no definition furni:%ld", long(item.id), long(usr->id), long(item.definition_id));
        }
    }
    if (entries.empty()) {
        send(*c, InventoryItemsComposer{1, -1, {}});  // as Arcturus, for an empty inventory: fragment -1 of 1
        return;
    }

    std::vector<size_t> sizes;
    for (const InventoryEntry& e : entries) sizes.push_back(InventoryItemsComposer::estimate(*e.item));
    const std::vector<size_t> starts = fragment_starts(sizes, FRAGMENT_BUDGET, INVENTORY_ITEMS_PER_FRAGMENT);
    std::vector<std::pair<size_t, size_t>> fragments;  // [begin, end) in entries
    for (size_t f = 0; f < starts.size(); f++) fragments.emplace_back(starts[f], f + 1 < starts.size() ? starts[f + 1] : entries.size());
    for (size_t f = 0; f < fragments.size(); f++) {
        const std::span<const InventoryEntry> part(entries.data() + fragments[f].first, fragments[f].second - fragments[f].first);
        if (!send(*c, InventoryItemsComposer{int32_t(fragments.size()), int32_t(f), part})) {
            LOGW(TAG, "InventoryItems fragment %zu of %zu for user %ld not sent", f, fragments.size(), long(usr->id));
            return;
        }
    }
}

}  // namespace

std::vector<size_t> fragment_starts(std::span<const size_t> sizes, size_t budget, size_t max_items) {
    std::vector<size_t> starts = {0};
    size_t bytes = 0;
    for (size_t i = 0; i < sizes.size(); i++) {
        if (i > starts.back() && (bytes + sizes[i] > budget || i - starts.back() >= max_items)) {
            starts.push_back(i);
            bytes = 0;
        }
        bytes += sizes[i];
    }
    return starts;
}

void send_inventory_items(Hotel& h, User& user) {
    std::vector<int32_t> ids;
    for (const inventory::Item& item : user.inventory.items.items())
        if (std::ranges::find(ids, item.definition_id) == ids.end()) ids.push_back(item.definition_id);
    const UserRef ref = user.ref();
    const bool queued = h.item_definitions.fetch(
        ids, [&h, ref](bool ok, std::vector<items::Definition>& definitions) { send_items(h, ref, ok, definitions); });
    if (!queued) {
        LOGW(TAG, "Redis queue full: only the cached definitions for user %ld's inventory", long(user.id));
        std::vector<items::Definition> cached;
        for (int32_t id : ids) cached.push_back(h.item_definitions.find(id));
        send_items(h, ref, false, cached);
    }
}

void notify_new_items(User& user, std::span<const int32_t> item_ids) {
    Connection* c = connection_of(user);
    if (!c || item_ids.empty()) return;
    send(*c, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, item_ids});
    send(*c, InventoryRefreshComposer{});
}

}  // namespace hotel
