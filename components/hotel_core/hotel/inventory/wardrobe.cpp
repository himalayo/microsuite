#include "hotel/inventory/wardrobe.hpp"
#include "core/wipe.hpp"

#include <algorithm>
#include <utility>

#include "hotel/users/users.hpp"

namespace hotel::inventory {

bool WardrobeComponent::owns(int32_t clothing_id) const { return std::ranges::find(clothing_, clothing_id) != clothing_.end(); }

bool WardrobeComponent::add_clothing(int32_t clothing_id) {
    if (owns(clothing_id)) return false;
    clothing_.push_back(clothing_id);
    owner_.mark_saved();
    return true;
}

WardrobeLook* WardrobeComponent::find_look(int32_t slot) {
    const auto it = std::ranges::find(looks_, slot, &WardrobeLook::slot);
    return it == looks_.end() ? nullptr : &*it;
}

bool WardrobeComponent::save_look(int32_t slot, std::string_view look, std::string_view gender) {
    if ((gender != "M" && gender != "F") || look.size() > MAX_LOOK) return false;
    if (WardrobeLook* saved = find_look(slot)) {
        saved->look = look;
        saved->gender = gender[0];
    } else {
        if (looks_.size() >= MAX_LOOKS) return false;
        looks_.push_back(WardrobeLook{slot, std::string(look), gender[0]});
    }
    owner_.mark_saved();
    return true;
}

std::vector<const WardrobeLook*> WardrobeComponent::looks_by_slot() const {
    std::vector<const WardrobeLook*> out;
    for (const WardrobeLook& l : looks_) out.push_back(&l);
    std::ranges::sort(out, {}, &WardrobeLook::slot);
    return out;
}

void WardrobeComponent::restore_clothing(int32_t clothing_id) {
    if (!owns(clothing_id)) clothing_.push_back(clothing_id);
}

void WardrobeComponent::wipe() {
    for (WardrobeLook& l : looks_) core::wipe(l.look);
}

void WardrobeComponent::restore_look(WardrobeLook look) {
    if ((look.gender != 'M' && look.gender != 'F') || look.look.size() > MAX_LOOK) return;
    if (WardrobeLook* saved = find_look(look.slot))
        *saved = std::move(look);  // a slot again, as a later row of Arcturus's table: its value, where the first one was
    else if (looks_.size() < MAX_LOOKS)
        looks_.push_back(std::move(look));
}

}  // namespace hotel::inventory
