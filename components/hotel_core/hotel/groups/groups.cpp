#include "hotel/groups/groups.hpp"

namespace hotel {

Group& GroupStore::create() {
    const int32_t id = next_id_++;
    Group& g = groups_[id];
    g.id = id;
    changed(g);
    return g;
}

Group* GroupStore::find(int32_t id) {
    const auto it = groups_.find(id);
    return it == groups_.end() ? nullptr : &it->second;
}

const Group* GroupStore::find(int32_t id) const {
    const auto it = groups_.find(id);
    return it == groups_.end() ? nullptr : &it->second;
}

bool GroupStore::remove(int32_t id) {
    if (groups_.erase(id) == 0) return false;
    if (on_change_) on_change_(id);
    return true;
}

Group* GroupStore::restore(int32_t id) {
    if (id <= 0 || groups_.contains(id)) return nullptr;
    Group& g = groups_[id];
    g.id = id;
    reserve_ids(id + 1);
    return &g;
}

}  // namespace hotel
