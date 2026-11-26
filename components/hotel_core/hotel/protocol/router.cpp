#include "hotel/protocol/router.hpp"

#include <algorithm>

#include "platform/platform.hpp"

namespace hotel {

namespace {
const char* TAG = "router";
}  // namespace

bool Router::add(uint16_t header, Handler handler, Needs needs) {
    auto it = std::ranges::lower_bound(routes_, header, {}, &Route::header);
    if (it != routes_.end() && it->header == header) {
        LOGE(TAG, "packet %u has a handler already: the second is not added", unsigned(header));
        refused_++;
        return false;
    }
    routes_.insert(it, Route{header, needs, handler});
    return true;
}

const Router::Route* Router::find(uint16_t header) const {
    auto it = std::ranges::lower_bound(routes_, header, {}, &Route::header);
    return it != routes_.end() && it->header == header ? &*it : nullptr;
}

bool Router::dispatch(Hotel& h, Connection& c, uint16_t header, Reader& r) const {
    const Route* route = find(header);
    if (!route) return true;  // unknown packets are ignored
    if (route->needs == Needs::login && (!c.authed || !c.user)) return true;
    return route->handler(h, c, r);
}

}  // namespace hotel
