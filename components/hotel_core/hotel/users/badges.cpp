#include "hotel/users/badges.hpp"

#include <string>
#include <utility>
#include <vector>

#include "hotel/common/permissions.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using inventory::Badge;
using inventory::BadgesComponent;

// [int32 n]([int32 id][str code])*[int32 m]([int32 slot][str code])*: Arcturus's InventoryBadgesComposer, the worn ones by slot.
class InventoryBadgesComposer : public Composer {
public:
    explicit InventoryBadgesComposer(const BadgesComponent& badges)
        : Composer(packets::out::INVENTORY_BADGES), badges_(badges) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(badges_.badges().size()));
        for (const Badge& b : badges_.badges()) w.i32(b.id).str(b.code);
        const std::vector<const Badge*> worn = badges_.worn();
        w.i32(int32_t(worn.size()));
        for (const Badge* b : worn) w.i32(b->slot).str(b->code);
    }

private:
    const BadgesComponent& badges_;
};

// Arcturus's staff badges: those of a rank. A user keeps one only with a rank that has it.
void take_staff_badges(Hotel&, const UserLoggedIn& e) {
    for (const Rank& rank : RANKS)
        if (!rank.badge.empty() && rank.badge != e.user.rank().badge) e.user.inventory.badges.remove(rank.badge);
}

}  // namespace

bool on_request_badges(Hotel&, Connection& c, Reader&) {
    send(c, InventoryBadgesComposer{c.user->inventory.badges});
    return true;
}

bool on_request_wearing_badges(Hotel& h, Connection& c, Reader& r) {
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    const User* u = h.users.find_by_id(user_id);
    send(c, UserBadgesComposer{user_id, u ? u->inventory.badges.worn() : std::vector<const Badge*>{}});
    return true;
}

bool on_wear_badges(Hotel& h, Connection& c, Reader& r) {
    std::vector<std::pair<int32_t, std::string>> slots;
    while (r.remaining() > 0 && int32_t(slots.size()) < BadgesComponent::MAX_WORN) {
        const int32_t slot = r.i32();
        std::string code(r.str());
        if (!r.ok()) return false;
        slots.emplace_back(slot, std::move(code));
    }
    const std::vector<const Badge*> worn = c.user->inventory.badges.wear(slots);
    h.events.publish(h, BadgesWorn{*c.user, worn});  // the room shows them
    return true;
}

void listen_badges(Events& events) { events.listen<UserLoggedIn>(take_staff_badges); }

}  // namespace hotel
