// The monthly Habbo Club gift: a member may choose one offer of the catalog's club_gift page for each club month begun
// (inventory::ClubComponent counts them). The page's offers are in Redis, as scripts/load_catalog.py puts them (catalog:club_gifts),
// and are read for each request, like the rest of the catalog.
#pragma once

#include "hotel/events.hpp"

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// ClubGiftInfo, as Arcturus's RequestClubGiftsEvent: the days until the next gift, the gifts left to choose, and the offers with
// the club days each needs. With no offers when Redis cannot be reached.
bool on_club_gift_info(Hotel& h, Connection& c, Reader& r);

// CatalogSelectClubGiftEvent: the offer of that name is given, one of each furniture it has, and counted as a gift chosen.
// AlertPurchaseFailed when the name is empty, no gift is left, there is no such offer, or the user has not been in the club long
// enough for it.
bool on_select_club_gift(Hotel& h, Connection& c, Reader& r);

// ClubGiftNotification with the gifts left to choose, when there are any: at login (SubscriptionHabboClub.processUnclaimed) and on
// joining the club (onCreated).
void listen_club_gifts(Events& events);

}  // namespace hotel
