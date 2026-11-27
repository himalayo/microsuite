// The marketplace, as Arcturus's MarketPlace does it as Nitro sees it: a user puts an item of their inventory up for sale (one the
// marketplace takes), takes it back while it is not sold, and collects the credits of what sold; others find the cheapest offer of
// each furniture the catalog sells (catalog:market, from scripts/load_catalog.py), look at its prices and buy it, paying a 1%
// commission. Offers are kept in hotel/marketplace/market.hpp.
//
// Not kept: the scripter's ticket Arcturus opens on one who offers what may not be sold, and its cache of the offers found (which
// only ever shows them as they were).
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;
class Router;

// MarketplaceCanMakeOfferResult: always yes.
bool on_market_can_sell(Hotel& h, Connection& c, Reader& r);
// [int32 price][int32 type][int32 item].
bool on_market_sell(Hotel& h, Connection& c, Reader& r);
bool on_market_own_offers(Hotel& h, Connection& c, Reader& r);
// [int32 offer].
bool on_market_take_back(Hotel& h, Connection& c, Reader& r);
bool on_market_offers(Hotel& h, Connection& c, Reader& r);
bool on_market_item_stats(Hotel& h, Connection& c, Reader& r);
// [int32 offer].
bool on_market_buy(Hotel& h, Connection& c, Reader& r);
bool on_market_redeem(Hotel& h, Connection& c, Reader& r);

void route_marketplace(Router& router);

}  // namespace hotel
