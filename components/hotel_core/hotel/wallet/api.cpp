// The wallet module's part of the hotel's API (wallet.proto): credits, and activity points by type, as Arcturus's giveCredits,
// givePixels and givePoints move them.
#include <algorithm>
#include <charconv>
#include <optional>
#include <string_view>

#include "hotel/api/services.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel::wallet_api {

namespace {

constexpr int32_t CREDITS = -1;  // not an activity point type

// "credits", or an activity point type by number.
std::optional<int32_t> currency_of(const char* name) {
    const std::string_view s = name ? name : "";
    if (s == "credits") return CREDITS;
    int32_t type = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), type);
    if (s.empty() || ec != std::errc{} || end != s.data() + s.size() || type < 0) return std::nullopt;
    return type;
}

void answer_amount(const api::Reply& reply, int32_t amount) {
    hotel_api_Answer a = hotel_api_Answer_init_zero;
    a.which_module = hotel_api_Answer_wallet_tag;
    a.module.wallet.which_result = hotel_wallet_Answer_amount_tag;
    a.module.wallet.result.amount.amount = amount;
    reply(a);
}

void balance(Hotel& h, const api::Reply& reply, const hotel_wallet_Balance& r) {
    const User* u = h.users.find_by_id(r.user_id);
    const std::optional<int32_t> currency = currency_of(r.currency);
    if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
    if (!currency) return reply.status(hotel_api_Status_BAD_REQUEST);
    answer_amount(reply, *currency == CREDITS ? u->credits() : u->currency(*currency));
}

void credit(Hotel& h, const api::Reply& reply, const hotel_wallet_Credit& r) {
    User* u = h.users.find_by_id(r.user_id);
    const std::optional<int32_t> currency = currency_of(r.currency);
    if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
    if (!currency || r.amount == 0) return reply.status(hotel_api_Status_BAD_REQUEST);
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
    answer_amount(reply, now);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_wallet_Request& request) {
    switch (request.which_call) {
        case hotel_wallet_Request_balance_tag: return balance(h, reply, request.call.balance);
        case hotel_wallet_Request_credit_tag: return credit(h, reply, request.call.credit);
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::wallet_api
