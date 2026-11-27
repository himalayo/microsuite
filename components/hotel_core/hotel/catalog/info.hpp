// What the catalog tells besides its pages, as Arcturus answers it: the Habbo Club offers and the club's payday, one offer by its
// offer id, vouchers, the marketplace's rules and whether the recycler is open.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// [int32 window]: HabboClubOffers, the enabled offers that are no deal (Redis's catalog:club_offers), each with the date the club
// would end were it bought now: after what is left of the user's club, or from now.
bool on_club_offers(Hotel& h, Connection& c, Reader& r);

// ScrSendKickbackInfo, Arcturus's SubscriptionHabboClub.calculatePayday: the day the user's first club began, and, while they are in
// the club and the payday is on (subscriptions.hc.payday.*), the days of their club streak, the credits that streak earns and the
// minutes to the payday (negative once its date has passed, which nothing moves on here). The hotel pays no payday and counts no
// credits spent towards one, so those are 0.
bool on_kickback_info(Hotel& h, Connection& c, Reader& r);

// [int32 offer_id]: ProductOffer, the offer of that offer_id (the last loaded, as Arcturus's offerDefs), as its page shows it;
// nothing for an offer_id no offer has.
bool on_product_offer(Hotel& h, Connection& c, Reader& r);

// [str code]: VoucherRedeemError. The hotel has no vouchers (the base data has none): a code with a space is a technical error (1),
// any other is not a voucher (0).
bool on_redeem_voucher(Hotel& h, Connection& c, Reader& r);

// MarketplaceConfiguration: Arcturus's fixed rules (MarketplaceConfigComposer).
bool on_marketplace_config(Hotel& h, Connection& c, Reader& r);

// RecyclerStatus: open, with no wait (Arcturus's ReloadRecyclerComposer).
bool on_recycler_status(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
