#include "hotel/moderation/tickets.hpp"

#include "core/config.hpp"

namespace hotel {

Ticket* TicketStore::create(int64_t now_s) {
    if (tickets_.size() >= core::MAX_TICKETS) return nullptr;
    const int32_t id = next_id_++;
    Ticket& t = tickets_[id];
    t.id = id;
    t.created_s = now_s;
    changed(t);
    return &t;
}

Ticket* TicketStore::find(int32_t id) {
    const auto it = tickets_.find(id);
    return it == tickets_.end() ? nullptr : &it->second;
}

void TicketStore::close(int32_t id) {
    if (tickets_.erase(id) && on_change_) on_change_(id);
}

Ticket* TicketStore::restore(int32_t id) {
    if (id <= 0 || tickets_.contains(id)) return nullptr;
    Ticket& t = tickets_[id];
    t.id = id;
    next_id_ = std::max(next_id_, id + 1);
    return &t;
}

}  // namespace hotel
