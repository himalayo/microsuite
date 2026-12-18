#include "hotel/inventory/items.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "core/wipe.hpp"
#include "hotel/users/users.hpp"

namespace hotel::inventory {

namespace {
int32_t unsigned_id(int32_t id) { return id < 0 && id != INT32_MIN ? -id : id; }
}  // namespace

const Item* ItemsComponent::find(int32_t id) const {
    const auto it = std::ranges::find(items_, unsigned_id(id), &Item::id);
    return it == items_.end() ? nullptr : &*it;
}

const Item* ItemsComponent::add(int32_t definition_id, std::string extradata, int32_t limited_number, int32_t limited_stack) {
    if (full() || next_id_ == INT32_MAX) return nullptr;  // INT32_MAX: out of ids
    if (extradata.empty()) extradata = "0";
    if (extradata.size() > MAX_EXTRADATA) extradata.resize(MAX_EXTRADATA);
    owner_.mark_saved();
    return &items_.emplace_back(Item{next_id_++, definition_id, std::move(extradata), limited_number, limited_stack});
}

bool ItemsComponent::remove(int32_t id) {
    const auto it = std::ranges::find(items_, unsigned_id(id), &Item::id);
    if (it == items_.end()) return false;
    items_.erase(it);
    owner_.mark_saved();
    return true;
}

void ItemsComponent::mark_from_gift(int32_t id) {
    const auto it = std::ranges::find(items_, unsigned_id(id), &Item::id);
    if (it != items_.end()) it->from_gift = true;
}

void ItemsComponent::wipe() {
    for (Item& item : items_) core::wipe(item.extradata);
}

bool ItemsComponent::receive(Item item, bool over_limit) {
    if (!restore(std::move(item), over_limit)) return false;
    owner_.mark_saved();
    return true;
}

bool ItemsComponent::restore(Item item, bool over_limit) {
    if ((full() && !over_limit) || item.id < 1 || item.id == INT32_MAX || find(item.id)) return false;
    if (item.extradata.empty()) item.extradata = "0";
    if (item.extradata.size() > MAX_EXTRADATA) item.extradata.resize(MAX_EXTRADATA);
    next_id_ = std::max(next_id_, item.id + 1);
    items_.push_back(std::move(item));
    return true;
}

}  // namespace hotel::inventory
