// Each module's part of the hotel's API: what handles its requests (in hotel/<module>/api.cpp). hotel/api/api.cpp sends each
// request to its module's.
#pragma once

#include "hotel/api/api.hpp"
#include "hotel/bots/bots.pb.h"
#include "hotel/common/settings.pb.h"
#include "hotel/inventory/inventory.pb.h"
#include "hotel/moderation/moderation.pb.h"
#include "hotel/pets/pets.pb.h"
#include "hotel/users/users.pb.h"
#include "hotel/wallet/wallet.pb.h"

namespace hotel {
namespace users_api { void serve(Hotel& h, const api::Reply& reply, const hotel_users_Request& request); }
namespace inventory_api { void serve(Hotel& h, const api::Reply& reply, const hotel_inventory_Request& request); }
namespace bots_api { void serve(Hotel& h, const api::Reply& reply, const hotel_bots_Request& request); }
namespace pets_api { void serve(Hotel& h, const api::Reply& reply, const hotel_pets_Request& request); }
namespace settings_api { void serve(Hotel& h, const api::Reply& reply, const hotel_settings_Request& request); }
namespace wallet_api { void serve(Hotel& h, const api::Reply& reply, const hotel_wallet_Request& request); }
namespace moderation_api { void serve(Hotel& h, const api::Reply& reply, const hotel_moderation_Request& request); }
}  // namespace hotel
