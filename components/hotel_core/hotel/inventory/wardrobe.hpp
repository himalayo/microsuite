// What a user keeps to dress in: the clothing they own (catalog_clothing ids, whose definitions are in Redis, loaded by
// scripts/load_clothing.py: see hotel/users/clothing.hpp), and the outfits saved in the wardrobe's slots (Arcturus's users_wardrobe).
// Both are saved with the user (hotel/persist/persist.hpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hotel {
struct User;
}  // namespace hotel

namespace hotel::inventory {

struct WardrobeLook {
    int32_t slot = 0;
    std::string look;
    char gender = 'M';  // 'M' or 'F'
};

class WardrobeComponent {
public:
    static constexpr size_t MAX_LOOK = 256;   // users_wardrobe.look's varchar(256)
    static constexpr size_t MAX_LOOKS = 20;   // slots kept: the client offers 20 at most (to VIP)

    explicit WardrobeComponent(User& owner) : owner_(owner) {}

    bool owns(int32_t clothing_id) const;
    // False when the user already owns it.
    bool add_clothing(int32_t clothing_id);
    // In the order they were added.
    std::span<const int32_t> clothing() const { return clothing_; }

    // Saves the outfit in the slot, over what was there (Arcturus's SaveWardrobeEvent). False, and nothing changed, when the gender
    // is not 'M' or 'F' (Arcturus's HabboGender.valueOf throws), the look is longer than MAX_LOOK, or the slot is new and there are
    // MAX_LOOKS already.
    bool save_look(int32_t slot, std::string_view look, std::string_view gender);
    // The outfits, in the order their slots were first saved.
    std::span<const WardrobeLook> looks() const { return looks_; }
    // The outfits by slot, as they are sent (Arcturus sends its map's order, which means nothing to the client).
    std::vector<const WardrobeLook*> looks_by_slot() const;

    // What was saved (hotel/persist). Marks nothing; what save_look would refuse is left out.
    void restore_clothing(int32_t clothing_id);
    void restore_look(WardrobeLook look);
    // The outfits wiped (core/wipe.hpp), as their user is removed.
    void wipe();

private:
    WardrobeLook* find_look(int32_t slot);

    User& owner_;
    std::vector<int32_t> clothing_;
    std::vector<WardrobeLook> looks_;
};

}  // namespace hotel::inventory
