#include "hotel/catalog/routes.hpp"

#include "hotel/catalog/club_gifts.hpp"
#include "hotel/catalog/info.hpp"
#include "hotel/catalog/recycler.hpp"
#include "hotel/catalog/pages.hpp"
#include "hotel/catalog/purchase.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"

namespace hotel {

void route_catalog(Router& router) {
    namespace in = packets::in;
    router.add(in::REQUEST_CATALOG_MODE, on_catalog_mode);
    router.add(in::REQUEST_CATALOG_PAGE, on_catalog_page);
    router.add(in::CATALOG_BUY_ITEM, on_catalog_buy);
    router.limit(in::CATALOG_BUY_ITEM, 250);  // Arcturus's CatalogBuyItemEvent.getRatelimit
    router.add(in::CATALOG_PURCHASE_GIFT, on_catalog_buy_gift);
    router.limit(in::CATALOG_PURCHASE_GIFT, 500);  // Arcturus's CatalogBuyItemAsGiftEvent.getRatelimit
    router.add(in::REQUEST_DISCOUNT, on_discount);
    router.add(in::REQUEST_GIFT_CONFIGURATION, on_gift_configuration);
    router.add(in::GET_CLUB_GIFT_INFO, on_club_gift_info);
    router.add(in::SELECT_CLUB_GIFT, on_select_club_gift);
    router.add(in::GET_CLUB_OFFERS, on_club_offers);
    router.add(in::GET_KICKBACK_INFO, on_kickback_info);
    router.add(in::GET_PRODUCT_OFFER, on_product_offer);
    router.add(in::REDEEM_VOUCHER, on_redeem_voucher);
    router.limit(in::REDEEM_VOUCHER, 500);  // Arcturus's RedeemVoucherEvent.getRatelimit
    router.add(in::GET_MARKETPLACE_CONFIG, on_marketplace_config);
    router.add(in::GET_RECYCLER_STATUS, on_recycler_status);
    router.add(in::GET_RECYCLER_PRIZES, on_recycler_prizes);
    router.add(in::RECYCLE, on_recycle);
}

}  // namespace hotel
