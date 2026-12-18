#include "hotel/marketplace/marketplace.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "core/clock.hpp"
#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/marketplace/market.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

constexpr const char* MARKET_KEY = "catalog:market";  // definition id: its catalog_items rows' names, tab separated
constexpr int64_t SECONDS_A_DAY = 86400;
constexpr size_t MAX_LISTED = 250;

int64_t now_s() { return core::now_us() / core::US_PER_S; }
// The day of a time on core::now_us()'s clock, as MySQL's DATE(from_unixtime(...)) (in UTC), counted from 1970.
int64_t day_of(int64_t s) {
    const int64_t unix_s = s + core::unix_offset_s();
    return unix_s >= 0 ? unix_s / SECONDS_A_DAY : (unix_s - SECONDS_A_DAY + 1) / SECONDS_A_DAY;
}

using Definitions = std::unordered_map<int32_t, items::Definition>;

// The definitions of the offers' items (and of extra ids), then done with them by id: those Redis has.
template <class Done>
void with_definitions(Hotel& h, std::vector<int32_t> extra, Done done) {
    std::set<int32_t> ids(extra.begin(), extra.end());
    for (const auto& [id, o] : h.marketplace.offers()) ids.insert(o.item.definition_id);
    std::vector<int32_t> list(ids.begin(), ids.end());
    h.item_definitions.fetch(list, [&h, list, done = std::move(done)](bool, std::vector<items::Definition>& defs) mutable {
        Definitions by_id;
        for (size_t i = 0; i < list.size() && i < defs.size(); i++)
            if (defs[i]) by_id.emplace(list[i], defs[i]);
        done(h, by_id);
    });
}

const items::ItemDefinition* definition_of(const Definitions& defs, int32_t id) {
    const auto it = defs.find(id);
    return it == defs.end() ? nullptr : it->second.get();
}

// MarketPlaceOffer.getType: 3 a limited edition, 2 wall furniture, 1 floor furniture.
int32_t offer_type(const MarketOffer& o, const items::ItemDefinition& d) {
    if (o.item.limited_stack > 0) return 3;
    return d.type() == items::FurnitureType::Wall ? 2 : 1;
}

void write_item(Writer& w, const MarketOffer& o, const items::ItemDefinition& d) {
    const int32_t type = offer_type(o, d);
    w.i32(type).i32(d.sprite_id());
    if (type == 3) w.i32(o.item.limited_number).i32(o.item.limited_stack);
    else if (type == 2) w.str("");
    else w.i32(0).str("");
}

std::vector<MarketOffer*> own_offers(Hotel& h, int32_t user_id) {
    std::vector<MarketOffer*> out;
    for (auto& [id, o] : h.marketplace.offers())
        if (o.seller_id == user_id) out.push_back(&o);
    return out;
}

// ---- composers ----

class IntsComposer : public Composer {
public:
    IntsComposer(uint16_t header, std::vector<int32_t> values) : Composer(header), values_(std::move(values)) {}
protected:
    void body(Writer& w) const override {
        for (const int32_t v : values_) w.i32(v);
    }
private:
    std::vector<int32_t> values_;
};

// Arcturus's MarketplaceOwnItemsComposer: the credits waiting, and each offer with its minutes left while open.
class OwnOffersComposer : public Composer {
public:
    OwnOffersComposer(std::vector<MarketOffer*> offers, const Definitions& defs, int64_t now)
        : Composer(packets::out::MARKET_OWN_OFFERS), offers_(std::move(offers)), defs_(defs), now_(now) {}
protected:
    void body(Writer& w) const override {
        int32_t waiting = 0;
        for (const MarketOffer* o : offers_)
            if (o->state == MarketState::Sold) waiting += o->price;
        w.i32(waiting).i32(int32_t(offers_.size()));
        for (const MarketOffer* o : offers_) {
            const items::ItemDefinition* d = definition_of(defs_, o->item.definition_id);
            if (!d) continue;
            w.i32(o->id).i32(int32_t(o->state));
            write_item(w, *o, *d);
            w.i32(o->price);
            w.i32(o->state == MarketState::Open ? int32_t((o->listed_s + MARKET_OFFER_S - now_) / 60) : 0);
            w.i32(0);
        }
    }
private:
    std::vector<MarketOffer*> offers_;
    const Definitions& defs_;
    int64_t now_;
};

class CancelledComposer : public Composer {
public:
    CancelledComposer(int32_t offer_id, bool success) : Composer(packets::out::MARKET_CANCELLED), id_(offer_id), success_(success) {}
protected:
    void body(Writer& w) const override { w.i32(id_).boolean(success_); }
private:
    int32_t id_;
    bool success_;
};

// One line of the offers found: the cheapest offer of a furniture (and limited edition), how many there are at that price.
struct Listed {
    const MarketOffer* offer;
    const items::ItemDefinition* definition;
    int32_t count = 0;
    int32_t sold_today = 0;
};

class OffersComposer : public Composer {
public:
    explicit OffersComposer(std::vector<Listed> listed) : Composer(packets::out::MARKET_OFFERS), listed_(std::move(listed)) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(listed_.size()));
        for (const Listed& l : listed_) {
            w.i32(l.offer->id).i32(1);
            write_item(w, *l.offer, *l.definition);
            const int32_t price = with_commission(l.offer->price);
            w.i32(price).i32(0).i32(price).i32(l.count);  // the average of the cheapest is their price
        }
        w.i32(int32_t(listed_.size()));
    }
private:
    std::vector<Listed> listed_;
};

// ---- the offers found (Arcturus's getOffers) ----

bool like(std::string_view s, std::string_view part) { return part.empty() || text::icontains(s, part); }

std::vector<Listed> find_offers(Hotel& h, const Definitions& defs, const std::map<int32_t, std::vector<std::string>>& catalog,
                                int32_t min, int32_t max, std::string_view search, int32_t sort) {
    const int64_t now = now_s(), today = day_of(now);
    auto& offers = h.marketplace.offers();
    // The cheapest open price of each furniture, over all its limited editions.
    std::map<int32_t, int32_t> cheapest;
    for (const auto& [id, o] : offers) {
        if (o.state != MarketState::Open || o.listed_s <= now - MARKET_OFFER_S) continue;
        const auto [it, added] = cheapest.emplace(o.item.definition_id, o.price);
        if (!added) it->second = std::min(it->second, o.price);
    }
    std::map<std::tuple<int32_t, int32_t, int32_t>, Listed> groups;  // by furniture and limited edition
    for (const auto& [id, o] : offers) {
        if (o.state != MarketState::Open || o.listed_s <= now - MARKET_OFFER_S || o.price != cheapest[o.item.definition_id]) continue;
        const items::ItemDefinition* d = definition_of(defs, o.item.definition_id);
        const auto rows = catalog.find(o.item.definition_id);
        if (!d || rows == catalog.end()) continue;  // not sold in the catalog
        const int32_t price = with_commission(o.price);
        if (min > 0 && price < min) continue;
        if (max > 0 && max > min && price > max) continue;
        // One row for each of its catalog rows the search finds.
        const int32_t matches = int32_t(std::ranges::count_if(rows->second, [&](const std::string& name) {
            return like(d->public_name(), search) || like(name, search);
        }));
        if (matches == 0) continue;
        Listed& l = groups.try_emplace({o.item.definition_id, o.item.limited_number, o.item.limited_stack}, Listed{&o, d}).first->second;
        l.count += matches;
    }
    std::vector<Listed> out;
    for (auto& [key, l] : groups) {
        for (const auto& [id, o] : offers)
            if (o.state == MarketState::Sold && o.item.definition_id == l.offer->item.definition_id && day_of(o.sold_s) == today)
                l.sold_today++;
        out.push_back(l);
    }
    const auto by = [sort](const Listed& a, const Listed& b) {
        switch (sort) {
            case 6: return a.count < b.count;
            case 5: return a.count > b.count;
            case 4: return a.sold_today < b.sold_today;
            case 3: return a.sold_today > b.sold_today;
            case 2: return a.offer->price < b.offer->price;
            default: return a.offer->price > b.offer->price;
        }
    };
    std::ranges::stable_sort(out, by);
    if (out.size() > MAX_LISTED) out.resize(MAX_LISTED);
    return out;
}

// ---- prices of a furniture (Arcturus's serializeItemInfo), by its sprite ----

class ItemStatsComposer : public Composer {
public:
    ItemStatsComposer(Hotel& h, const Definitions& defs, int32_t sprite) : Composer(packets::out::MARKET_ITEM_STATS) {
        const int64_t now = now_s(), today = day_of(now);
        const auto is = [&](const MarketOffer& o) {
            const items::ItemDefinition* d = definition_of(defs, o.item.definition_id);
            return d && d->sprite_id() == sprite;
        };
        int64_t week_sum = 0, week_n = 0;
        int32_t on_sale = 0;
        std::map<int64_t, std::pair<int64_t, int32_t>> days;  // listed on: sum of prices, how many
        for (const auto& [id, o] : h.marketplace.offers()) {
            if (!is(o)) continue;
            const int64_t ago = today - day_of(o.listed_s);
            if (o.state == MarketState::Sold && ago <= 7) week_sum += o.price, week_n++;
            if (o.state == MarketState::Open && o.listed_s >= now - MARKET_OFFER_S) on_sale++;
            if (o.state == MarketState::Sold && o.item.limited_stack == 0 && ago <= 30) {
                auto& [sum, n] = days[day_of(o.listed_s)];
                sum += o.price;
                n++;
            }
        }
        values_ = {with_commission(week_n ? int32_t(week_sum / week_n) : 0), on_sale, 30, int32_t(days.size())};
        for (const auto& [day, sum_n] : days)
            values_.insert(values_.end(), {-int32_t(today - day), with_commission(int32_t(sum_n.first / sum_n.second)), sum_n.second});
        values_.insert(values_.end(), {1, sprite});
    }
protected:
    void body(Writer& w) const override {
        for (const int32_t v : values_) w.i32(v);
    }
private:
    std::vector<int32_t> values_;
};

}  // namespace

// Arcturus's MarketplaceSellItemComposer(1, 0, 0), less the last, which Nitro does not read.
bool on_market_can_sell(Hotel&, Connection& c, Reader&) { return send(c, IntsComposer{packets::out::MARKET_CAN_SELL, {1, 0}}), true; }

// Arcturus's SellItemEvent and sellItem.
bool on_market_sell(Hotel& h, Connection& c, Reader& r) {
    const int32_t price = r.i32();
    r.i32();
    const int32_t item_id = r.i32();
    if (!r.ok()) return false;
    const inventory::Item* item = c.user->inventory.items.find(item_id);
    if (!item) return true;
    h.item_definitions.fetch({item->definition_id}, [&h, user_id = c.user->id, item_id, price](bool, std::vector<items::Definition>& defs) {
        User* u = h.users.find_by_id(user_id);
        const inventory::Item* item = u ? u->inventory.items.find(item_id) : nullptr;
        if (!item || defs.empty() || !defs[0]) return;
        // A scripter, to Arcturus (which opens a ticket on them): an item the marketplace does not take, or a price below nothing;
        // here also one past the most the client is told it may ask.
        if (!defs[0]->allow_marketplace() || price < 0 || price > MAX_MARKET_PRICE) return send_to(*u, IntsComposer{packets::out::ALERT_PURCHASE_FAILED, {0}});
        send_to(*u, IntsComposer{packets::out::INVENTORY_ITEM_REMOVED, {item_id}});
        send_to(*u, InventoryRefreshComposer{});
        const MarketOffer* offer = h.marketplace.add(u->id, *item, price, now_s());
        if (offer) u->inventory.items.remove(item_id);
        send_to(*u, IntsComposer{packets::out::MARKET_POSTED, {offer ? 1 : 2}});  // POST_SUCCESS, FAILED_TECHNICAL_ERROR
    });
    return true;
}

// Arcturus's MarketplaceOwnItemsComposer: an open offer past its two days is closed as it is shown.
bool on_market_own_offers(Hotel& h, Connection& c, Reader&) {
    with_definitions(h, {}, [user_id = c.user->id](Hotel& h, const Definitions& defs) {
        User* u = h.users.find_by_id(user_id);
        if (!u) return;
        const int64_t now = now_s();
        std::vector<MarketOffer*> mine = own_offers(h, user_id);
        for (MarketOffer* o : mine)
            if (o->state == MarketState::Open && o->listed_s + MARKET_OFFER_S - now <= 0) {
                o->state = MarketState::Closed;
                h.marketplace.changed(*o);
            }
        send_to(*u, OwnOffersComposer{std::move(mine), defs, now});
    });
    return true;
}

// Arcturus's takeBackItem: an offer not sold back into the inventory. One sold is not taken back, and nothing is said (Arcturus
// says it failed only when its database does).
bool on_market_take_back(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    MarketOffer* o = h.marketplace.find(id);
    User& u = *c.user;
    if (!o || o->seller_id != u.id) return true;
    if (o->state != MarketState::Sold && u.inventory.items.receive(o->item)) {
        const int32_t item_id = o->item.id;
        h.marketplace.remove(id);
        send(c, CancelledComposer{id, true});
        send(c, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, item_id});
        send(c, InventoryRefreshComposer{});
    }
    return true;
}

// [int32 min][int32 max][str search][int32 sort]: MarketplaceOffers, the cheapest offer of each furniture the catalog sells.
bool on_market_offers(Hotel& h, Connection& c, Reader& r) {
    const int32_t min = r.i32(), max = r.i32();
    std::string search{r.str()};
    const int32_t sort = r.i32();
    if (!r.ok()) return false;
    std::vector<core::redis::Command> commands;
    std::vector<int32_t> ids;
    for (const auto& [id, o] : h.marketplace.offers())
        if (std::ranges::find(ids, o.item.definition_id) == ids.end()) ids.push_back(o.item.definition_id);
    if (ids.empty()) return send(c, OffersComposer{{}}), true;
    core::redis::Command hmget{"HMGET", MARKET_KEY};
    for (const int32_t id : ids) hmget.push_back(std::to_string(id));
    query_for(h, *c.user, {std::move(hmget)}, [ids, min, max, search, sort](Hotel& h, User& u, core::redis::Result& res) {
        std::map<int32_t, std::vector<std::string>> catalog;
        if (res.ok && !res.replies.empty())
            for (size_t i = 0; i < ids.size() && i < res.replies[0].items.size(); i++) {
                const auto& reply = res.replies[0].items[i];
                if (!reply.is_bulk()) continue;
                std::vector<std::string>& names = catalog[ids[i]];
                std::string_view rest = reply.str;
                for (size_t tab; (tab = rest.find('\t')) != std::string_view::npos; rest.remove_prefix(tab + 1)) names.emplace_back(rest.substr(0, tab));
                names.emplace_back(rest);
            }
        with_definitions(h, {}, [user_id = u.id, catalog = std::move(catalog), min, max, search, sort](Hotel& h, const Definitions& defs) {
            if (User* u = h.users.find_by_id(user_id)) send_to(*u, OffersComposer{find_offers(h, defs, catalog, min, max, search, sort)});
        });
    });
    return true;
}

// [int32 type][int32 sprite]: MarketplaceItemStats.
bool on_market_item_stats(Hotel& h, Connection& c, Reader& r) {
    r.i32();
    const int32_t sprite = r.i32();
    if (!r.ok()) return false;
    with_definitions(h, {}, [user_id = c.user->id, sprite](Hotel& h, const Definitions& defs) {
        if (User* u = h.users.find_by_id(user_id)) send_to(*u, ItemStatsComposer{h, defs, sprite});
    });
    return true;
}

// Arcturus's buyItem.
bool on_market_buy(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const MarketOffer* o = h.marketplace.find(id);
    if (!o) return true;
    // Arcturus's sendErrorMessage looks the furniture up by the item's own id, as if it were its definition's.
    with_definitions(h, {o->item.id}, [user_id = c.user->id, id](Hotel& h, const Definitions& defs) {
        User* u = h.users.find_by_id(user_id);
        MarketOffer* o = h.marketplace.find(id);
        if (!u || !o) return;
        const int32_t price = with_commission(o->price);
        if (o->state != MarketState::Open) {
            // MarketplaceBuyError UPDATES: how many offers (in any state) that furniture has, the first of them and its price.
            const items::ItemDefinition* d = definition_of(defs, o->item.id);
            int32_t count = 0;
            const MarketOffer* first = nullptr;
            for (const auto& [oid, x] : h.marketplace.offers()) {
                const items::ItemDefinition* xd = definition_of(defs, x.item.definition_id);
                if (!d || !xd || xd->sprite_id() != d->sprite_id()) continue;
                count++;
                if (!first) first = &x;
            }
            send_to(*u, IntsComposer{packets::out::MARKET_BUY_RESULT, {3, count, first ? first->id : 0, first ? with_commission(first->price) : 0}});
            return;
        }
        if (price > u->credits()) return send_to(*u, IntsComposer{packets::out::MARKET_BUY_RESULT, {4, 0, id, price}});  // NOT_ENOUGH_CREDITS
        if (!u->inventory.items.receive(o->item)) return;
        o->state = MarketState::Sold;
        o->sold_s = now_s();
        h.marketplace.changed(*o);
        u->add_credits(-int64_t(price));
        if (price != 0) send_to(*u, UserCreditsComposer{*u});
        send_to(*u, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, o->item.id});
        send_to(*u, InventoryRefreshComposer{});
        send_to(*u, IntsComposer{packets::out::MARKET_BUY_RESULT, {1, 0, id, price}});  // REFRESH
    });
    return true;
}

// Arcturus's getCredits: the prices of what was sold, the offers kept without a seller.
bool on_market_redeem(Hotel& h, Connection& c, Reader&) {
    User& u = *c.user;
    int64_t credits = 0;
    for (MarketOffer* o : own_offers(h, u.id)) {
        if (o->state != MarketState::Sold) continue;
        credits += o->price;
        o->seller_id = NO_SELLER;
        h.marketplace.changed(*o);
    }
    if (credits == 0) return true;
    u.add_credits(credits);
    send(c, UserCreditsComposer{u});
    return true;
}

void route_marketplace(Router& router) {
    namespace in = packets::in;
    router.add(in::MARKET_CAN_SELL, on_market_can_sell);
    router.add(in::MARKET_SELL, on_market_sell);
    router.limit(in::MARKET_SELL, 500);  // Arcturus's SellItemEvent.getRatelimit
    router.add(in::MARKET_OWN_OFFERS, on_market_own_offers);
    router.add(in::MARKET_TAKE_BACK, on_market_take_back);
    router.add(in::MARKET_OFFERS, on_market_offers);
    router.limit(in::MARKET_OFFERS, 500);  // Arcturus's RequestOffersEvent.getRatelimit
    router.add(in::MARKET_ITEM_STATS, on_market_item_stats);
    router.add(in::MARKET_BUY, on_market_buy);
    router.add(in::MARKET_REDEEM, on_market_redeem);
}

}  // namespace hotel
