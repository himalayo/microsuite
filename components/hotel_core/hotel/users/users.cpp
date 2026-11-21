#include <string_view>

#include "core/crypto.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

UserStore g_users;

User* UserStore::find_by_id(int32_t id) {
    for (User& usr : slots_) {
        if (usr.id == id) {
            return &usr;
        }
    }
    return nullptr;
}

const User* UserStore::find_by_id(int32_t id) const {
    for (const User& usr : slots_)
        if (usr.id == id) return &usr;
    return nullptr;
}

User* UserStore::find_by_username(std::string_view username) {
    core::Digest user_hash = core::sha256(username);
    for (User& user : slots_) {
        if (core::digest_equal(user_hash, user.username_hash)) return &user;
    }
    return nullptr;
}

}  // namespace hotel
