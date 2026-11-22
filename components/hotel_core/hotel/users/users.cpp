#include <list>
#include <string_view>

#include "core/crypto.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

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

bool UserStore::remove(UserRef ref) {
    return std::erase_if(slots_, [ref](const User& u) {
               return u.id == ref.id && !u.room && u.loading_room == 0 && !u.connection;
           }) > 0;
}

User* UserStore::find_by_username(std::string_view username) {
    core::Digest user_hash = core::sha256(username);
    for (User& user : slots_) {
        if (core::digest_equal(user_hash, user.username_hash)) return &user;
    }
    return nullptr;
}

}  // namespace hotel
