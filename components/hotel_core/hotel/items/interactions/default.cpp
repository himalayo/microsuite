// InteractionDefault's onClick, and what the modules share.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "hotel/common/java.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"

namespace hotel::items::interactions {

namespace {

const char* TAG = "items";

// Those with rights step the state on, through the definition's states.
void step_on_click(Hotel& h, const FurnitureClicked& e) {
    RoomItem& item = e.item;
    if (!item.interaction().steps_on_click() || !has_rights(e.room, e.user)) return;
    if (item.extradata.empty()) item.extradata = "0";
    const int32_t states = item.definition->state_count();
    if (states <= 0) return;
    int32_t state = 0;
    if (!java::parse_int(item.extradata, state)) state = 0;
    item.extradata = std::to_string((int64_t(state) + 1) % states);
    h.rooms.changed(e.room);
    update_item_state(e.room, item);
}

}  // namespace

bool with_definition(Hotel& h, const User& u, int32_t definition_id, std::string_view what,
                     std::function<void(const Definition&)> then) {
    if (const Definition def = h.item_definitions.find(definition_id)) {
        then(def);
        return true;
    }
    const bool queued = h.item_definitions.fetch({definition_id}, [then = std::move(then)](bool, std::vector<Definition>& defs) {
        if (!defs.empty() && defs[0]) then(defs[0]);
    });
    if (!queued) LOGW(TAG, "Redis queue full: user %ld's %.*s not placed", long(u.id), int(what.size()), what.data());
    return queued;
}

void listen_default(RoomEvents& events) { events.listen<FurnitureClicked>(step_on_click); }

}  // namespace hotel::items::interactions
