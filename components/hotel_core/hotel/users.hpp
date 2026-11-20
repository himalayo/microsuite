#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/clock.hpp"
#include "core/config.hpp"
#include "core/crypto.hpp"
#include "hotel/inventory/inventory.hpp"
#include "hotel/navigator.hpp"
#include "hotel/permissions.hpp"

namespace hotel {

struct User {
    User() : inventory(*this) {}
    // The inventory refers back to this User, so a copy would point at the original: users stay in place in UserStore.
    User(const User&) = delete;
    User& operator=(const User&) = delete;

    int32_t id = -1;
    std::string username = "";
    std::string motto = "";
    std::string look = "hr-115-42.hd-195-19.ch-3030-82.lg-275-1408.fa-1201.ca-1804-64";
    core::Digest username_hash{};
    int32_t home_room = 0;
    bool online = false;  // true while the user has a /hotel connection
    int32_t credits = 2500;
    int32_t pixels = 500;
    int32_t points = 10;
    std::string gender = "M";
    uint32_t respect_points_received = 0;
    uint32_t respect_points_given = 0;
    uint32_t respect_points_to_give = 3;
    uint32_t pet_respect_points_to_give = 3;
    bool allow_name_change = false;
    const Rank* rank = &DEFAULT_RANK;  // an entry of RANKS, never null
    int32_t achievement_score = 0;
    std::vector<int32_t> favorite_rooms;  // room ids
    std::vector<SavedSearch> saved_searches;
    bool got_default_saved_searches = false;  // DEFAULT_SAVED_SEARCHES have been added and sent, on the first login since boot
    int64_t club_message_last_modified_s = 0;  // when UserClub was last sent, for its "minutes since last modified"
    inventory::UserInventory inventory;
};

class UserStore {
public:
    User* find_by_id(int32_t id);
    User* find_by_username(std::string_view username);
    // The existing user, or a new one. nullptr when every slot is taken: users are never removed.
    User* add(std::string_view username) {
        User* usr = this->find_by_username(username);
        if (usr) return usr;
        usr = this->find_by_id(-1);
        if (!usr) return nullptr;
        usr->id = this->count_;
        this->count_++;
        usr->username_hash = core::sha256(username);
        usr->username = std::string(username.data(), username.size());
        usr->club_message_last_modified_s = core::now_us() / core::US_PER_S;  // as Arcturus starts it, when the user is loaded
        return usr;
    }

    auto begin() { return slots_.begin(); }
    auto end() { return slots_.end(); }

private:
    uint32_t count_ = 1;
    std::array<User, core::MAX_SESSIONS> slots_{};
};

extern UserStore g_users;
}  // namespace hotel
