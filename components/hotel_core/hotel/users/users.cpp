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
    unindex_name(*it);
    it->wipe();
    by_id_.erase(ref.id);
    slots_.erase(it);
    return true;
}

void User::wipe() {
    core::wipe(username_);
    core::wipe(look_);
    core::wipe(motto_);
    core::wipe(name_checked);
    inventory.items.wipe();
    inventory.wardrobe.wipe();
}

void UserStore::index_name(User& u) { by_name_.emplace(text::lowered(u.username_), &u); }

void UserStore::unindex_name(const User& u) {
    const auto [first, last] = by_name_.equal_range(text::lowered(u.username_));
    for (auto it = first; it != last; ++it)
        if (it->second == &u) return void(by_name_.erase(it));
}

bool UserStore::name_available(std::string_view name, const User* except) const {
    if (!core::valid_username(name)) return false;
    const auto [first, last] = by_name_.equal_range(text::lowered(std::string(name)));
    for (auto it = first; it != last; ++it)
        if (it->second != except) return false;
    return !(naming_.reserved && naming_.reserved(name));
}

UserStore::Renamed UserStore::rename(User& user, std::string_view name) {
    if (!may_rename(user)) return Renamed::not_allowed;
    if (!core::valid_username(name)) return Renamed::invalid;
    // Their own name in another case is theirs already: reserved, as their own account holds it.
    if (!text::iequals(user.username_, name) && !name_available(name, &user)) return Renamed::taken;
    unindex_name(user);
    std::string old = std::exchange(user.username_, std::string(name));
    index_name(user);
    user.mark(changed::USERNAME);
    if (naming_.renamed) naming_.renamed(user, old);
    return Renamed::ok;
}

User* UserStore::find_by_username(std::string_view username) {
    const auto [first, last] = by_name_.equal_range(text::lowered(std::string(username)));
    for (auto it = first; it != last; ++it)
        if (it->second->username_ == username) return it->second;
    return nullptr;
}

std::vector<User*> UserStore::with_name_prefix(std::string_view prefix) {
    std::vector<User*> out;
    for (auto it = by_name_.lower_bound(prefix); it != by_name_.end() && it->first.starts_with(prefix); ++it) out.push_back(it->second);
    return out;
}

}  // namespace hotel
