// Each module's part of the hotel's API: its handlers, declared from its .proto by scripts/gen_protos.sh in its .api.hpp and
// defined in hotel/<module>/api.cpp; its generated serve() decodes a request and hands it to the call's handler. hotel/api/api.cpp
// sends each request to its module's serve().
#pragma once

#include "hotel/api/api.hpp"
#include "hotel/bots/bots.api.hpp"
#include "hotel/commands/commands.api.hpp"
#include "hotel/common/settings.api.hpp"
#include "hotel/inventory/inventory.api.hpp"
#include "hotel/moderation/moderation.api.hpp"
#include "hotel/pets/pets.api.hpp"
#include "hotel/rooms/rooms.api.hpp"
#include "hotel/users/users.api.hpp"
#include "hotel/wallet/wallet.api.hpp"
