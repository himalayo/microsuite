#include <list>
#include <string_view>
#include <utility>

#include "core/accounts.hpp"
#include "core/crypto.hpp"
#include "core/wipe.hpp"
#include "hotel/common/text.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

User* UserStore::find_by_id(int32_t id) {
    const auto it = by_id_.find(id);
    return it == by_id_.end() ? nullptr : it->second;
}

const User* UserStore::find_by_id(int32_t id) const {
    const auto it = by_id_.find(id);
    return it == by_id_.end() ? nullptr : it->second;
}

bool UserStore::remove(UserRef ref) {
    const auto it = std::ranges::find_if(slots_, [ref](const User& u) {
        return u.id == ref.id && !u.room && u.room_state.loading_room == 0 && !u.connection;
    });
    if (it == slots_.end()) return false;
    it->wipe();
    by_id_.erase(ref.id);
    slots_.erase(it);
    return true;
}

void User::wipe() {
    core::wipe(username_);
    core::wipe(username_hash.data(), username_hash.size());
    core::wipe(look_);
    core::wipe(motto_);
    core::wipe(name_checked);
    inventory.items.wipe();
    inventory.wardrobe.wipe();
}

bool UserStore::name_available(std::string_view name, const User* except) const {
    if (!core::valid_username(name)) return false;
    for (const User& u : slots_)
        if (&u != except && text::iequals(u.username_, name)) return false;
    return !(naming_.reserved && naming_.reserved(name));
}

UserStore::Renamed UserStore::rename(User& user, std::string_view name) {
    if (!may_rename(user)) return Renamed::not_allowed;
    if (!core::valid_username(name)) return Renamed::invalid;
    // Their own name in another case is theirs already: reserved, as their own account holds it.
    if (!text::iequals(user.username_, name) && !name_available(name, &user)) return Renamed::taken;
    std::string old = std::exchange(user.username_, std::string(name));
    user.username_hash = core::sha256(name);
    user.mark(changed::USERNAME);
    if (naming_.renamed) naming_.renamed(user, old);
    return Renamed::ok;
}

User* UserStore::find_by_username(std::string_view username) {
    core::Digest user_hash = core::sha256(username);
    for (User& user : slots_) {
        if (core::digest_equal(user_hash, user.username_hash)) return &user;
    }
    return nullptr;
}

}  // namespace hotel
