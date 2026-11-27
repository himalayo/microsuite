#include "hotel/catalog/recycler.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/redis.hpp"
#include "hotel/catalog/catalog.hpp"
#include "hotel/catalog/composers.hpp"
#include "hotel/common/settings.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

constexpr int32_t MOST_ITEMS = 500;  // a recycling of more is not one the client makes

struct Prize {
    std::string name, type;
    int32_t sprite = 0;
};

// [int32 rarities]([int32 rarity][int32 chance][int32 prizes]([string name][int32 1][string type][int32 sprite])*)*
class RecyclerPrizesComposer : public Composer {
public:
    RecyclerPrizesComposer(std::map<int32_t, std::vector<Prize>> prizes, std::vector<int32_t> chances)
        : Composer(packets::out::RECYCLER_PRIZES), prizes_(std::move(prizes)), chances_(std::move(chances)) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(prizes_.size()));
        size_t i = 0;
        for (const auto& [rarity, prizes] : prizes_) {
            w.i32(rarity).i32(chances_[i++]).i32(int32_t(prizes.size()));
            for (const Prize& p : prizes) w.str(p.name).i32(1).str(p.type).i32(p.sprite);
        }
    }
private:
    std::map<int32_t, std::vector<Prize>> prizes_;
    std::vector<int32_t> chances_;  // of each rarity, in order
};

std::string chance_key(int32_t rarity) { return "hotel.ecotron.rarity.chance." + std::to_string(rarity); }

}  // namespace

bool on_recycler_prizes(Hotel& h, Connection& c, Reader&) {
    query_for(h, *c.user, {{"LRANGE", "catalog:recycler", "0", "-1"}}, [](Hotel& h, User& u, core::redis::Result& res) {
        std::map<int32_t, std::vector<Prize>> prizes;
        if (res.ok && !res.replies.empty())
            catalog::for_each_line(res.replies[0], [&](std::string_view line) {
                catalog::Fields f(line);
                const auto rarity = f.next_i32();
                f.next();  // the definition
                Prize p{std::string(f.next()), std::string(f.next())};
                const auto sprite = f.next_i32();
                if (!rarity || !sprite || !f.done()) return;
                p.sprite = *sprite;
                prizes[*rarity].push_back(std::move(p));
            });
        std::vector<std::string> keys;
        for (const auto& [rarity, _] : prizes) keys.push_back(chance_key(rarity));
        with_settings(h, u, keys, [prizes = std::move(prizes)](Hotel&, User& u, const Settings& s) mutable {
            std::vector<int32_t> chances;
            for (const auto& [rarity, _] : prizes) chances.push_back(s.i32(chance_key(rarity), 0));
            send_to(u, RecyclerPrizesComposer{std::move(prizes), std::move(chances)});
        });
    });
    return true;
}

bool on_recycle(Hotel& h, Connection& c, Reader& r) {
    const int32_t count = r.i32();
    if (!r.ok() || count < 0 || count > MOST_ITEMS) return r.ok();
    std::vector<int32_t> ids;
    for (int32_t i = 0; i < count; i++) ids.push_back(r.i32());
    if (!r.ok()) return false;
    with_settings(h, *c.user, {"recycler.value"}, [ids = std::move(ids)](Hotel& h, User& u, const Settings& s) {
        if (int32_t(ids.size()) < s.i32("recycler.value", 8)) return;
        for (const int32_t id : ids)
            if (!u.inventory.items.find(id)) return;  // as Arcturus, nothing said
        // Recyclable or not, each once or not, none is given a prize box here (recycler.hpp): refused, as one with no prize is.
        send_to(u, AlertPurchaseFailedComposer{AlertPurchaseFailedComposer::SERVER_ERROR});
    });
    return true;
}

}  // namespace hotel
