#include "hotel/inventory/badges.hpp"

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

}  // namespace hotel::inventory
