#include "hotel/catalog/routes.hpp"

#include "hotel/catalog/club_gifts.hpp"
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
    router.add(in::REQUEST_DISCOUNT, on_discount);
    router.add(in::REQUEST_GIFT_CONFIGURATION, on_gift_configuration);
    router.add(in::GET_CLUB_GIFT_INFO, on_club_gift_info);
    router.add(in::SELECT_CLUB_GIFT, on_select_club_gift);
}

}  // namespace hotel
