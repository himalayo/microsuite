// The badges a user has, kept in RAM. Arcturus keeps them in users_badges; its BadgesComponent.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hotel::inventory {

struct Badge {
    int32_t id;  // unique in the hotel, from 1
    std::string code;
    int32_t slot = 0;  // 0: not worn
};

class BadgesComponent {
public:
    // The badge with this code, ignoring case as Arcturus's getBadge does, or nullptr. Valid until the next badge is added.
    Badge* find(std::string_view code) {
        auto same = [code](const Badge& b) {
            return std::ranges::equal(b.code, code, [](char x, char y) { return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y)); });
        };
        auto it = std::ranges::find_if(badges_, same);
        return it == badges_.end() ? nullptr : &*it;
    }

    // A new badge with the next free id. Valid until the next badge is added.
    Badge& add(std::string code) { return badges_.emplace_back(Badge{next_id_++, std::move(code)}); }

    std::span<const Badge> badges() const { return badges_; }

private:
    inline static int32_t next_id_ = 1;  // game thread only
    std::vector<Badge> badges_;
};

}  // namespace hotel::inventory
