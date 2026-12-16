// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/api/api.proto: change the .proto, not this.

// A client of the hotel's API, typed: a Local (local.hpp, its own thread, or posted to the game thread for tests) and each
// module's calls, by name.
//
//   hotel::api::Client api(hotel, {.name = "staff", .grants = Grants().module<users::Api>()});
//   api.users.get_user({.username = "ann", .online = true}, [](const Result<users::User>& user) { ... });
//
// Event handlers (api.commands.on_invoked...) are set before anything is sent: they are called on the client's thread.
#pragma once

#include "hotel/rooms/rooms.api.hpp"
#include "hotel/users/users.api.hpp"
#include "hotel/inventory/inventory.api.hpp"
#include "hotel/bots/bots.api.hpp"
#include "hotel/pets/pets.api.hpp"
#include "hotel/common/settings.api.hpp"
#include "hotel/commands/commands.api.hpp"
#include "hotel/wallet/wallet.api.hpp"
#include "hotel/moderation/moderation.api.hpp"
#include "hotel/api/local.hpp"

namespace hotel::api {

class Client {
public:
    Client(Api& api, Local::Options options);
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    Local& local() { return local_; }
    bool connected() const { return local_.connected(); }

private:
    Local local_;  // made first, and gone last

public:
    rooms::Api rooms{local_};
    users::Api users{local_};
    inventory::Api inventory{local_};
    bots::Api bots{local_};
    pets::Api pets{local_};
    settings::Api settings{local_};
    commands::Api commands{local_};
    wallet::Api wallet{local_};
    moderation::Api moderation{local_};
};

}  // namespace hotel::api
