// The wallet module's part of the hotel's API (wallet.proto): credits, and activity points by type, as Arcturus's giveCredits,
// givePixels and givePoints move them.
#include <algorithm>
#include <charconv>
#include <optional>
#include <string_view>

#include "hotel/wallet/wallet.api.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel::wallet_api {

namespace msg = api::wallet;

namespace {

constexpr int32_t CREDITS = -1;  // not an activity point type

// "credits", or an activity point type by number.
std::optional<int32_t> currency_of(std::string_view s) {
    if (s == "credits") return CREDITS;
    int32_t type = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), type);
    if (s.empty() || ec != std::errc{} || end != s.data() + s.size() || type < 0) return std::nullopt;
    return type;
}

}  // namespace

void balance(Hotel& h, const msg::Balance& r, api::Answer<msg::Amount> answer) {
    const User* u = h.users.find_by_id(r.user_id);
    const std::optional<int32_t> currency = currency_of(r.currency);
    if (!u) return answer.status(api::Status::NOT_FOUND);
    if (!currency) return answer.status(api::Status::BAD_REQUEST);
    answer({.amount = *currency == CREDITS ? u->credits() : u->currency(*currency)});
}

void credit(Hotel& h, const msg::Credit& r, api::Answer<msg::Amount> answer) {
    User* u = h.users.find_by_id(r.user_id);
    const std::optional<int32_t> currency = currency_of(r.currency);
    if (!u) return answer.status(api::Status::NOT_FOUND);
    if (!currency || r.amount == 0) return answer.status(api::Status::BAD_REQUEST);
    int32_t now = 0;
    if (*currency == CREDITS) {
        now = int32_t(std::clamp<int64_t>(int64_t(u->credits()) + r.amount, INT32_MIN, INT32_MAX));
        u->set_credits(now);
        if (u->online()) send_to(*u, UserCreditsComposer{*u});
    } else {
        now = u->add_currency(*currency, r.amount);
        // Duckets as Arcturus's givePixels tells them (every balance); the other types as givePoints does.
        if (u->online() && *currency == 0) send_to(*u, UserCurrencyComposer{*u});
        if (u->online() && *currency != 0) send_to(*u, UserPointsComposer{now, r.amount, *currency});
    }
    answer({.amount = now});
}

}  // namespace hotel::wallet_api
