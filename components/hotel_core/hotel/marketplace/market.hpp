// The marketplace's offers (Arcturus's marketplace_items): an item its seller took out of their inventory to sell for credits, open
// for two days; sold, its price waits for the seller to collect it, after which the offer is kept, without a seller, for the
// prices it shows. Kept by id in the MarketStore (Hotel::marketplace), saved one record each (hotel/persist).
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

#include "hotel/inventory/items.hpp"

struct cJSON;

namespace hotel {

struct Hotel;

enum class MarketState : int32_t { Open = 1, Sold = 2, Closed = 3 };

inline constexpr int64_t MARKET_OFFER_S = 172800;  // an offer stays open two days
inline constexpr int32_t NO_SELLER = -1;           // a sold offer whose credits were collected

// Arcturus's calculateCommision: what a buyer pays, a 1% commission on top, rounded up.
// The most an offer may ask, as MarketplaceConfigComposer tells the client. Arcturus has no limit: past about 2,126,000,000 the
// price with its commission wraps round below zero, and whoever buys it is paid for it.
constexpr int32_t MAX_MARKET_PRICE = 1000000;

constexpr int32_t with_commission(int32_t price) { return price + (price + 99) / 100; }

struct MarketOffer {
    int32_t id = 0;
    int32_t seller_id = 0;
    inventory::Item item;  // out of the seller's inventory until it is taken back or bought
    int32_t price = 0;     // what the seller asked, without the commission
    MarketState state = MarketState::Open;
    int64_t listed_s = 0, sold_s = 0;  // on core::now_us()'s clock
};

class MarketStore {
public:
    explicit MarketStore(std::function<void(int32_t)> on_offer = {}) : on_offer_(std::move(on_offer)) {}
    MarketStore(const MarketStore&) = delete;
    MarketStore& operator=(const MarketStore&) = delete;

    MarketOffer* find(int32_t id) {
        const auto it = offers_.find(id);
        return it == offers_.end() ? nullptr : &it->second;
    }
    std::map<int32_t, MarketOffer>& offers() { return offers_; }
    // A new offer, or nullptr when there are as many as there may be (core::MAX_MARKET_OFFERS).
    MarketOffer* add(int32_t seller_id, inventory::Item item, int32_t price, int64_t now_s);
    void remove(int32_t id) {
        if (offers_.erase(id)) changed(id);
    }
    void changed(int32_t id) {
        if (on_offer_) on_offer_(id);
    }
    void changed(const MarketOffer& o) { changed(o.id); }

    // ---- for hotel/persist ----
    MarketOffer* restore(int32_t id);
    int32_t next_id() const { return next_id_; }
    void reserve_ids(int32_t next) { next_id_ = std::max(next_id_, next); }

private:
    std::function<void(int32_t)> on_offer_;
    std::map<int32_t, MarketOffer> offers_;
    int32_t next_id_ = 1;
};

void market_offer_to_record(const MarketOffer& o, cJSON* record);
void market_offer_from_record(const cJSON* record, MarketOffer& o);

}  // namespace hotel
