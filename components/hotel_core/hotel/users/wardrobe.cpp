#include "hotel/users/wardrobe.hpp"

#include <string>
#include <utility>
#include <vector>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "wardrobe";

// [int32 1][int32 n]([int32 slot][str look][str gender])*: Arcturus's UserWardrobeComposer, the outfits by slot.
class UserWardrobeComposer : public Composer {
public:
    explicit UserWardrobeComposer(std::vector<const inventory::WardrobeLook*> looks)
        : Composer(packets::out::USER_WARDROBE), looks_(std::move(looks)) {}

protected:
    void body(Writer& w) const override {
        w.i32(1).i32(int32_t(looks_.size()));
        for (const inventory::WardrobeLook* l : looks_) {
            const char gender[2] = {l->gender, 0};
            w.i32(l->slot).str(l->look).str(gender);
        }
    }

private:
    std::vector<const inventory::WardrobeLook*> looks_;
};

}  // namespace

bool on_request_wardrobe(Hotel&, Connection& c, Reader&) {
    send(c, UserWardrobeComposer{c.user->inventory.wardrobe.looks_by_slot()});
    return true;
}

bool on_save_wardrobe(Hotel&, Connection& c, Reader& r) {
    const int32_t slot = r.i32();
    const std::string look(r.str());
    const std::string gender(r.str());
    if (!r.ok()) return false;
    if (!c.user->inventory.wardrobe.save_look(slot, look, gender))
        LOGI(TAG, "user %ld: outfit for slot %ld not saved", long(c.user->id), long(slot));
    return true;
}

}  // namespace hotel
