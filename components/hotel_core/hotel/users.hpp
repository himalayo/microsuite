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

constexpr int32_t DEFAULT_CURRENCIES[] = {0, 1, 2, 3, 4, 5, 101, 102, 103, 104, 105};

struct Currency {
    int32_t type;
    int32_t amount;
};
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
    bool in_room = false;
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
    // Progress in the achievements the user has started, by achievement id (see hotel/achievements.hpp).
    struct AchievementProgress {
        int32_t achievement_id;
        int32_t progress;
    };
    std::vector<AchievementProgress> achievements;
    // The user's progress in an achievement, or -1 when they have not started it (Arcturus's getAchievementProgress).
    int32_t achievement_progress(int32_t achievement_id) const {
        for (const AchievementProgress& p : achievements)
            if (p.achievement_id == achievement_id) return p.progress;
        return -1;
    }
    void set_achievement_progress(int32_t achievement_id, int32_t progress) {
        for (AchievementProgress& p : achievements)
            if (p.achievement_id == achievement_id) return void(p.progress = progress);
        achievements.push_back({achievement_id, progress});
    }

    // Activity points by currency type (Arcturus's users_currency): 0 for a type the user has none of.
    std::vector<Currency> currencies;
    int32_t currency(int32_t type) const {
        for (const Currency& c : currencies)
            if (c.type == type) return c.amount;
        return 0;
    }
    // Adds amount (which may be negative) and returns the new balance.
    int32_t add_currency(int32_t type, int32_t amount) {
        for (Currency& c : currencies)
            if (c.type == type) return c.amount += amount;
        currencies.push_back({type, amount});
        return amount;
    }
    std::vector<int32_t> favorite_rooms;  // room ids
    std::vector<SavedSearch> saved_searches;
    bool got_default_saved_searches = false;  // DEFAULT_SAVED_SEARCHES have been added and sent, on the first login since boot
    int64_t club_message_last_modified_s = 0;  // when UserClub was last sent, for its "minutes since last modified"
    inventory::UserInventory inventory;
};

class UserStore {
public:
    User* find_by_id(int32_t id);
    const User* find_by_id(int32_t id) const;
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
