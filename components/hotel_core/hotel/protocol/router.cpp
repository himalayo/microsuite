#include "hotel/protocol/router.hpp"

#include <algorithm>

#include "core/clock.hpp"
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

void Router::limit(uint16_t header, int32_t ms) {
    auto it = std::ranges::lower_bound(routes_, header, {}, &Route::header);
    if (it == routes_.end() || it->header != header) return LOGE(TAG, "packet %u has no handler to limit", unsigned(header));
    it->limit_us = int64_t(ms) * 1000;
}

const Router::Route* Router::find(uint16_t header) const {
    auto it = std::ranges::lower_bound(routes_, header, {}, &Route::header);
    return it != routes_.end() && it->header == header ? &*it : nullptr;
}

bool Router::dispatch(Hotel& h, Connection& c, uint16_t header, Reader& r) const {
    const Route* route = find(header);
    if (!route) return true;  // unknown packets are ignored
    if (route->needs == Needs::login && (!c.authed || !c.user)) return true;
    if (route->limit_us > 0) {
        const int64_t now = core::now_us();
        auto last = std::ranges::find(c.limited, header, &std::pair<uint16_t, int64_t>::first);
        if (last != c.limited.end() && now - last->second < route->limit_us) return true;  // too soon: dropped, as Arcturus
        if (last != c.limited.end()) last->second = now;
        else c.limited.emplace_back(header, now);
    }
    return route->handler(h, c, r);
}

}  // namespace hotel
