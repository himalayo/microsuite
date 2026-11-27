// What the hotel view shows besides rooms, as Arcturus's hotelview events: the countdown to a date, the campaign running, the next
// limited offer, the news with the hall of fame, and the bonus rare. The news comes from Redis's hotel_view:news, the rest from
// Arcturus's settings (hotel/common/settings.hpp), both loaded by scripts/load_settings.py.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;
class Router;

// [str date]: SecondsUntil, the seconds from now until the date, "yyyy-MM-dd HH:mm" in UTC, 0 once it has passed. A date that is
// not one gets nothing, as Arcturus's parse throws. (Arcturus's pattern, "yyyy-mm-dd hh:mm", reads the month as minutes: a date in
// January comes out the same.)
bool on_seconds_until(Hotel& h, Connection& c, Reader& r);

// [str scheduling]: CurrentTimingCode, with Arcturus's HotelViewDataEvent's reading of "date,code;date,code...": the first part and
// the code after its last comma (a first part with no comma is the code, sent with the whole text).
bool on_current_timing_code(Hotel& h, Connection& c, Reader& r);

// LimitedOfferAppearingNext, when hotel.view.ltdcountdown.enabled: the seconds until hotel.view.ltdcountdown.timestamp (-1 once it
// has passed), and the offer then, its page, item id and name (none before).
bool on_limited_offer_appearing_next(Hotel& h, Connection& c, Reader& r);

// Arcturus's RequestNewsListEvent: the campaign "gamesmaker", the xmasRoomComp hall of fame and the news.
bool on_promo_articles(Hotel& h, Connection& c, Reader& r);

// BonusRareInfo: the hotelview.promotional reward, the points it takes, and how many more of them (a currency, of
// hotelview.promotional.points.type) the user needs.
bool on_bonus_rare_info(Hotel& h, Connection& c, Reader& r);

void route_hotel_view(Router& router);

}  // namespace hotel
