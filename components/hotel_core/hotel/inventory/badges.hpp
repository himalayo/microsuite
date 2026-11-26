// The badges a user has, kept in RAM and saved with the user (hotel/persist). Arcturus keeps them in users_badges; its
// BadgesComponent. Every change goes through here, which marks the user changed::SAVED.
#pragma once

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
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
    static constexpr int32_t MAX_WORN = 5;  // the slots, as Nitro's and Arcturus's

    explicit BadgesComponent(User& owner) : owner_(owner) {}

    // The badge with this code, ignoring case as Arcturus's getBadge does, or nullptr. Valid until the next badge is added.
    const Badge* find(std::string_view code) const { return find_in(badges_, code); }

    // A new badge with the next free id. Valid until the next badge is added.
    const Badge& add(std::string code);
    void rename(const Badge& badge, std::string code);  // one of this user's

    std::span<const Badge> badges() const { return badges_; }
    // The badges worn, by slot: Arcturus's getWearingBadges.
    std::vector<const Badge*> worn() const;

    // Those of the user's badges worn in those slots (1 to MAX_WORN), and no others, as Arcturus's UserWearBadgeEvent: an empty
    // code, a badge the user does not have, one already given a slot, or a slot already used is skipped. The badges worn, in the
    // order given.
    std::vector<const Badge*> wear(std::span<const std::pair<int32_t, std::string>> slots);

    // Takes away the badges with this exact code.
    void remove(std::string_view code);

    // A saved badge (hotel/persist), with its id: later ids come after it. Marks nothing.
    void restore(Badge badge) {
        reserve_id(badge.id);
        badges_.push_back(std::move(badge));
    }
    // An id used before (hotel/persist's counter): new badges get later ones.
    static void reserve_id(int32_t id) {
        if (id >= next_id_ && id < INT32_MAX) next_id_ = id + 1;
    }
    // The id the next new badge gets: one hotel-wide sequence, saved so a badge's id is never reused (hotel/persist). Nitro tells
    // badges apart by id, as unseen ones.
    static int32_t next_id() { return next_id_; }

private:
    template <class Badges>
    static auto find_in(Badges& badges, std::string_view code) -> decltype(&badges[0]) {
        auto same = [code](const Badge& b) {
            return std::ranges::equal(b.code, code, [](char x, char y) { return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y)); });
        };
        auto it = std::ranges::find_if(badges, same);
        return it == badges.end() ? nullptr : &*it;
    }

    inline static int32_t next_id_ = 1;  // game thread only
    User& owner_;
    std::vector<Badge> badges_;
};

}  // namespace hotel::inventory
