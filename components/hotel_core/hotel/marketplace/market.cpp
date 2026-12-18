#include "hotel/marketplace/market.hpp"

#include "cJSON.h"
#include "core/config.hpp"
#include "hotel/common/record.hpp"

namespace hotel {

MarketOffer* MarketStore::add(int32_t seller_id, inventory::Item item, int32_t price, int64_t now_s) {
    if (offers_.size() >= core::MAX_MARKET_OFFERS) {
        // Full: the oldest offer whose credits were collected goes, which only the prices shown remember.
        const auto old = std::ranges::find_if(offers_, [](const auto& e) { return e.second.seller_id == NO_SELLER; });
        if (old == offers_.end()) return nullptr;
        remove(old->first);
    }
    if (next_id_ == INT32_MAX) return nullptr;
    MarketOffer& o = offers_[next_id_];
    o.id = next_id_++;
    o.seller_id = seller_id;
    o.item = std::move(item);
    o.price = price;
    o.listed_s = now_s;
    changed(o);
    return &o;
}

MarketOffer* MarketStore::restore(int32_t id) {
    if (id <= 0 || offers_.contains(id) || offers_.size() >= core::MAX_MARKET_OFFERS) return nullptr;
    MarketOffer& o = offers_[id];
    o.id = id;
    next_id_ = std::max(next_id_, id + 1);
    return &o;
}

using namespace record;

void market_offer_to_record(const MarketOffer& o, cJSON* rec) {
    add(rec, "seller", o.seller_id);
    add(rec, "price", o.price);
    add(rec, "state", int32_t(o.state));
    add_time(rec, "listed", o.listed_s);
    add_time(rec, "sold", o.sold_s);
    add(rec, "item", o.item.id);
    add(rec, "definition", o.item.definition_id);
    add(rec, "extradata", o.item.extradata);
    add(rec, "limited_number", o.item.limited_number);
    add(rec, "limited_stack", o.item.limited_stack);
}

void market_offer_from_record(const cJSON* rec, MarketOffer& o) {
    o.seller_id = int32(rec, "seller", NO_SELLER);
    o.price = std::clamp<int32_t>(int32(rec, "price", 0), 0, MAX_MARKET_PRICE);
    const int32_t state = int32(rec, "state", 3);
    o.state = state == 1 ? MarketState::Open : state == 2 ? MarketState::Sold : MarketState::Closed;  // MarketPlaceState.getType
    o.listed_s = time_s(rec, "listed", 0);
    o.sold_s = time_s(rec, "sold", 0);
    o.item.id = int32(rec, "item", 0);
    o.item.definition_id = int32(rec, "definition", 0);
    o.item.extradata = string(rec, "extradata", "0");
    if (o.item.extradata.empty()) o.item.extradata = "0";
    o.item.limited_number = int32(rec, "limited_number", 0);
    o.item.limited_stack = int32(rec, "limited_stack", 0);
    inventory::ItemsComponent::reserve_id(o.item.id);
}

}  // namespace hotel
