#include "hotel/rooms/rooms.hpp"

#include <algorithm>

#include "hotel/users/users.hpp"

namespace hotel {

RoomItem* RoomItems::push_back(RoomItem item) {
    if (!by_id_.emplace(item.id, uint32_t(items_.size())).second) return nullptr;
    return &items_.emplace_back(std::move(item));
}

bool RoomItems::erase(int32_t id) {
    const auto it = by_id_.find(id);
    if (it == by_id_.end()) return false;
    const uint32_t at = it->second;
    by_id_.erase(it);
    items_.erase(items_.begin() + at);
    for (uint32_t i = at; i < items_.size(); i++) by_id_[items_[i].id] = i;
    return true;
}

Room* RoomStore::create(int32_t owner_id, std::string_view owner_name, std::string_view name, std::string_view description, std::string_view model,
                        int32_t category, int32_t users_max, int32_t trade_mode) {
    if (rooms_.size() >= core::MAX_ROOMS) return nullptr;
    Room& r = *rooms_.emplace_back(std::make_unique<Room>());
    r.id = next_id_++;
    by_id_.emplace(r.id, &r);
    r.owner_id = owner_id;
    r.owner_name = owner_name;
    r.name = name;
    r.description = description;
    r.model = model;
    r.category = category;
    r.users_max = users_max;
    r.trade_mode = trade_mode;
    r.active = true;  // Arcturus loads the room it made
    changed(r);
    return &r;
}

Room* RoomStore::restore(int32_t id) {
    if (id <= 0 || find(id) || rooms_.size() >= core::MAX_ROOMS) return nullptr;
    Room& r = *rooms_.emplace_back(std::make_unique<Room>());
    r.id = id;
    by_id_.emplace(id, &r);
    next_id_ = std::max(next_id_, id + 1);
    return &r;
}

Room* RoomStore::find(int32_t id) {
    const auto it = by_id_.find(id);
    return it == by_id_.end() ? nullptr : it->second;
}

const Room* RoomStore::find(int32_t id) const { return const_cast<RoomStore*>(this)->find(id); }

bool RoomStore::remove(int32_t id) {
    if (by_id_.erase(id) == 0) return false;
    std::erase_if(rooms_, [id](const std::unique_ptr<Room>& r) { return r->id == id; });  // rare: rooms_ keeps the oldest first
    if (on_change_) on_change_(id);
    return true;
}

size_t RoomStore::owned_by(int32_t user_id) const {
    return size_t(std::ranges::count(all(), user_id, &Room::owner_id));
}

int32_t max_rooms(const User& user, int64_t now_s) {
    return user.inventory.club.active(now_s) ? MAXIMUM_ROOMS_HC : MAXIMUM_ROOMS_USER;
}

}  // namespace hotel
