#include "hotel/inventory/badges.hpp"

#include <algorithm>

#include "hotel/users/users.hpp"

namespace hotel::inventory {

const Badge& BadgesComponent::add(std::string code) {
    owner_.mark_saved();
    return badges_.emplace_back(Badge{next_id_++, std::move(code)});
}

void BadgesComponent::rename(const Badge& badge, std::string code) {
    for (Badge& b : badges_)
        if (&b == &badge) {
            b.code = std::move(code);
            owner_.mark_saved();
        }
}

std::vector<const Badge*> BadgesComponent::worn() const {
    std::vector<const Badge*> out;
    for (const Badge& b : badges_)
        if (b.slot > 0) out.push_back(&b);
    std::ranges::stable_sort(out, {}, &Badge::slot);
    return out;
}

std::vector<const Badge*> BadgesComponent::wear(std::span<const std::pair<int32_t, std::string>> slots) {
    for (Badge& b : badges_)
        if (b.slot != 0) {
            b.slot = 0;
            owner_.mark_saved();
        }
    std::vector<const Badge*> worn;
    for (const auto& [slot, code] : slots) {
        if (slot < 1 || slot > MAX_WORN || code.empty()) continue;
        Badge* b = find_in(badges_, code);
        if (!b || b->slot != 0 || std::ranges::any_of(worn, [slot](const Badge* w) { return w->slot == slot; })) continue;
        b->slot = slot;
        owner_.mark_saved();
        worn.push_back(b);
    }
    return worn;
}

void BadgesComponent::remove(std::string_view code) {
    if (std::erase_if(badges_, [code](const Badge& b) { return b.code == code; })) owner_.mark_saved();
}

}  // namespace hotel::inventory
