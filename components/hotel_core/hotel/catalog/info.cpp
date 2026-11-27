#include "hotel/catalog/info.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>
#include <string_view>
#include <vector>

#include "core/clock.hpp"
#include "core/redis.hpp"
#include "hotel/catalog/catalog.hpp"
#include "hotel/catalog/composers.hpp"
#include "hotel/common/dates.hpp"
#include "hotel/common/settings.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using core::resp::Reply;

constexpr const char* CLUB_OFFERS_KEY = "catalog:club_offers";
constexpr const char* OFFER_IDS_KEY = "catalog:offer_ids";
constexpr int64_t DAY_S = 86400;

int64_t clock_s() { return core::now_us() / 1'000'000; }

// A catalog:club_offers line: id, name, days, credits, points, points_type, vip, deal.
bool read_club_offer(std::string_view line, ClubOffer& out) {
    catalog::Fields f(line);
    const auto id = f.next_i32();
    const std::string_view name = f.next();
    const auto days = f.next_i32(), credits = f.next_i32(), points = f.next_i32(), points_type = f.next_i32();
    const auto vip = f.next_flag(), deal = f.next_flag();
    if (!id || !days || !credits || !points || !points_type || !vip || !deal || !f.done()) return false;
    out = {*id, name, *days, *credits, *points, *points_type, *vip, *deal};
    return true;
}

// "yyyy-MM-dd HH:mm:ss" in UTC as Unix seconds (Arcturus's Emulator.stringToDate); false when it is not one.
bool parse_date_time(std::string_view text, int64_t& out) {
    const std::string s(text);
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, sec = 0, used = 0;
    if (std::sscanf(s.c_str(), "%d-%d-%d %d:%d:%d%n", &y, &mo, &d, &h, &mi, &sec, &used) != 6 || size_t(used) != s.size()) return false;
    if (mo < 1 || mo > 12) return false;  // a month days_from_civil cannot take
    out = dates::days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + sec;
    return true;
}

// The credits a club streak of that many days earns: the most of "days=credits;..." whose days it has reached.
int32_t streak_reward(std::string_view streaks, int32_t days) {
    int32_t best = 0;
    for (const std::string_view part : catalog::java_split(streaks, ";")) {
        const size_t eq = part.find('=');
        if (eq == std::string_view::npos) continue;
        int at = 0, credits = 0;
        if (std::sscanf(std::string(part.substr(0, eq)).c_str(), "%d", &at) != 1 ||
            std::sscanf(std::string(part.substr(eq + 1)).c_str(), "%d", &credits) != 1)
            continue;
        if (days >= at && credits > best) best = credits;
    }
    return best;
}

}  // namespace

bool on_club_offers(Hotel& h, Connection& c, Reader& r) {
    r.i32();  // the window asking
    if (!r.ok()) return false;
    const auto deliver = [](User& u, const Reply* lines) {
        std::vector<ClubOffer> offers;
        if (lines && lines->type == Reply::Type::Array)
            for (const Reply& line : lines->items)
                if (ClubOffer o; line.is_bulk() && read_club_offer(line.str, o) && !o.deal) offers.push_back(o);
        const int64_t now = clock_s();
        const inventory::ClubPeriod* club = u.inventory.club.current(now);
        const int64_t from = std::max(now, club ? club->start_s + club->duration_s : now);
        std::vector<ClubOffersComposer::Date> ends;
        for (const ClubOffer& o : offers) {
            const std::tm tm = dates::utc(from + o.days * DAY_S);
            ends.push_back({tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday});
        }
        send_to(u, ClubOffersComposer{offers, ends});
    };
    const bool queued = query_for(h, *c.user, {{"LRANGE", CLUB_OFFERS_KEY, "0", "-1"}},
                                  [deliver](Hotel&, User& u, core::redis::Result& res) { deliver(u, res.ok ? &res.replies[0] : nullptr); });
    if (!queued) deliver(*c.user, nullptr);
    return true;
}

bool on_kickback_info(Hotel& h, Connection& c, Reader&) {
    with_settings(h, *c.user,
                  {"subscriptions.hc.payday.enabled", "subscriptions.hc.payday.next_date", "subscriptions.hc.payday.percentage",
                   "subscriptions.hc.payday.streak", "subscriptions.hc.payday.interval"},
                  [](Hotel&, User& u, const Settings& s) {
                      const int64_t now = clock_s();
                      const auto periods = u.inventory.club.periods();
                      const auto first = std::ranges::min_element(periods, {}, &inventory::ClubPeriod::start_s);
                      Kickback k;
                      k.first_club_day = first == periods.end() ? "" : dates::day_month_year(first->start_s);
                      k.percentage = s.i32("subscriptions.hc.payday.percentage", 10) / 100.0;
                      const inventory::ClubPeriod* club = u.inventory.club.current(now);
                      if (s.boolean("subscriptions.hc.payday.enabled", true) && club) {
                          k.streak_days = int32_t(std::max<int64_t>(0, (now - club->start_s) / DAY_S));
                          k.streak_reward = streak_reward(s.str("subscriptions.hc.payday.streak", "7=5;30=10;60=15;90=20;180=25;365=30"),
                                                          k.streak_days);
                          int64_t next = INT32_MAX;  // Arcturus's, for a date it cannot read
                          parse_date_time(s.str("subscriptions.hc.payday.next_date", "2023-01-15 00:00:00"), next);
                          const int64_t unix_now = core::unix_now_s();
                          // A payday gone by: Arcturus's scheduler pays out and moves the date on by the interval, every 10 s while it
                          // is still behind, so it is soon the first payday to come. That one, here.
                          // TODO: the payout itself (SubscriptionHabboClub.executePayDay).
                          const std::string_view interval = s.str("subscriptions.hc.payday.interval", "1 month");
                          for (int steps = 0; next < unix_now && steps < 100'000; steps++) {
                              const int64_t later = dates::after_interval(next, interval);
                              if (later <= next) break;  // an interval that goes nowhere: Arcturus's stays where it is
                              next = later;
                          }
                          k.minutes_to_payday = int32_t(std::clamp<int64_t>((next - unix_now) / 60, INT32_MIN, INT32_MAX));
                      }
                      send_to(u, KickbackInfoComposer{k});
                  });
    return true;
}

bool on_product_offer(Hotel& h, Connection& c, Reader& r) {
    const int32_t offer_id = r.i32();
    if (!r.ok()) return false;
    if (offer_id <= 0) return true;
    query_for(h, *c.user, {{"HGET", OFFER_IDS_KEY, std::to_string(offer_id)}}, [offer_id](Hotel& h, User& u, core::redis::Result& res) {
        if (!res.ok || !res.replies[0].is_bulk()) return;
        const std::string id = res.replies[0].str;
        query_for(h, u, {{"HGET", catalog::OFFER_KEY, "-1:" + id}, {"HGET", catalog::SOLD_KEY, id}},
                  [offer_id](Hotel&, User& u, core::redis::Result& res) {
                      if (!res.ok || !res.replies[0].is_bulk()) return;
                      const auto entry = catalog::PurchaseEntry::parse(res.replies[0].str);
                      if (!entry || entry->offer.offer_id != offer_id) return;
                      const auto sold = res.replies[1].is_bulk() ? catalog::Fields(res.replies[1].str).next_i32() : std::nullopt;
                      send_to(u, ProductOfferComposer{entry->offer, sold.value_or(0)});
                  });
    });
    return true;
}

bool on_redeem_voucher(Hotel&, Connection& c, Reader& r) {
    const std::string_view code = r.str();
    if (!r.ok()) return false;
    const bool spaced = code.find(' ') != std::string_view::npos;
    send(c, VoucherRedeemErrorComposer{spaced ? VoucherRedeemErrorComposer::TECHNICAL_ERROR : VoucherRedeemErrorComposer::INVALID_CODE});
    return true;
}

bool on_marketplace_config(Hotel&, Connection& c, Reader&) { return send(c, MarketplaceConfigComposer{}), true; }

bool on_recycler_status(Hotel&, Connection& c, Reader&) { return send(c, RecyclerStatusComposer{}), true; }

}  // namespace hotel
