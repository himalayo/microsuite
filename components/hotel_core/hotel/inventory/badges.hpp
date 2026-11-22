// The badges a user has, kept in RAM and saved with the user (hotel/persist). Arcturus keeps them in users_badges; its
// BadgesComponent. Every change goes through here, which marks the user changed::SAVED.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hotel {
struct User;
}  // namespace hotel

namespace hotel::inventory {

struct Badge {
    int32_t id;  // unique in the hotel, from 1
    std::string code;
    int32_t slot = 0;  // 0: not worn
};

class BadgesComponent {
public:
    explicit BadgesComponent(User& owner) : owner_(owner) {}

    // The badge with this code, ignoring case as Arcturus's getBadge does, or nullptr. Valid until the next badge is added.
    const Badge* find(std::string_view code) const {
        auto same = [code](const Badge& b) {
            return std::ranges::equal(b.code, code, [](char x, char y) { return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y)); });
        };
        auto it = std::ranges::find_if(badges_, same);
        return it == badges_.end() ? nullptr : &*it;
    }

    // A new badge with the next free id. Valid until the next badge is added.
    const Badge& add(std::string code);
    void rename(const Badge& badge, std::string code);  // one of this user's

    std::span<const Badge> badges() const { return badges_; }

    // A saved badge (hotel/persist), with its id: later ids come after it. Marks nothing.
    void restore(Badge badge) {
        next_id_ = std::max(next_id_, badge.id + 1);
        badges_.push_back(std::move(badge));
    }

private:
    inline static int32_t next_id_ = 1;  // game thread only
    User& owner_;
    std::vector<Badge> badges_;
};

}  // namespace hotel::inventory
