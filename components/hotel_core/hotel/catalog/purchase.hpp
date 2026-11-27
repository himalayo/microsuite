// Buying from the catalog: Arcturus's CatalogBuyItemEvent and CatalogManager.purchaseItem. The offer comes from Redis
// (catalog:offer, hotel/catalog/catalog.hpp), with the page it is bought from; the user pays in RAM, as everything else they own, and
// gets furniture (hotel/inventory/items.hpp), badges and effects. A limited edition's number comes from Redis too, where the sales
// are counted, so two hotels on one Redis never sell the same number.
//
// Not sold here, as the hotel has nothing to give for them: club and VIP (club_buy, vip_buy), rooms (room_bundle), bots, pets, music
// discs, group furniture, and the recent purchases page. Buying one is a SERVER_ERROR, logged.
//
// Gifts (CatalogBuyItemAsGiftEvent): one product, one of it, wrapped as hotel/items/gifts.hpp has it and handed to the receiver
// (online or not: every user is in RAM); badges go to the receiver straight away. The wrapping's item is catalog:gifts's.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

inline constexpr int64_t PURCHASE_COOLDOWN_S = 1;  // hotel.catalog.purchase.cooldown
inline constexpr int32_t LTD_DAILY_TOTAL = 10;     // hotel.purchase.ltd.limit.daily.total
inline constexpr int32_t LTD_DAILY_ITEM = 3;       // hotel.purchase.ltd.limit.daily.item
inline constexpr size_t TROPHY_TEXT_MAX = 300;     // hotel.trophies.length.max

// What count of an offer at price each costs: Arcturus's calculateDiscountedPrice, which gives some free when bulk (haveOffer),
// computed without its int overflow. Never below 0.
int64_t discounted_price(int32_t price, int32_t count, bool bulk);

bool on_catalog_buy(Hotel& h, Connection& c, Reader& r);
// [int32 page][int32 offer][str extradata][str receiver][str message][int32 wrapping sprite][int32 box][int32 ribbon][bool show sender]
bool on_catalog_buy_gift(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
