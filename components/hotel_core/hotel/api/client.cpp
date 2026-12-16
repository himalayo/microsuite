// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/api/api.proto: change the .proto, not this.

#include "hotel/api/client.hpp"

namespace hotel::api {

Client::Client(Api& api, Local::Options options) : local_(api, std::move(options)) {
    local_.on_event([this](const hotel_api_Event& e) {
        switch (e.which_module) {
            case hotel_api_Event_rooms_tag: rooms.dispatch(e.module.rooms); return;
            case hotel_api_Event_users_tag: users.dispatch(e.module.users); return;
            case hotel_api_Event_inventory_tag: inventory.dispatch(e.module.inventory); return;
            case hotel_api_Event_bots_tag: bots.dispatch(e.module.bots); return;
            case hotel_api_Event_pets_tag: pets.dispatch(e.module.pets); return;
            case hotel_api_Event_settings_tag: settings.dispatch(e.module.settings); return;
            case hotel_api_Event_commands_tag: commands.dispatch(e.module.commands); return;
            case hotel_api_Event_wallet_tag: wallet.dispatch(e.module.wallet); return;
            case hotel_api_Event_moderation_tag: moderation.dispatch(e.module.moderation); return;
            default: return;
        }
    });
}

}  // namespace hotel::api
