#include "hotel/hotel_view/hotel_view.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <string>
#include <string_view>
#include <vector>

#include "core/clock.hpp"
#include "core/redis.hpp"
#include "hotel/catalog/catalog.hpp"
#include "hotel/common/dates.hpp"
#include "hotel/common/settings.hpp"
#include "hotel/hotel.hpp"
#include "hotel/hotel_view/composers.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"

namespace hotel {

namespace {

constexpr size_t MAX_REWARD_NAME = 100;  // a longer one names no setting
constexpr size_t NEWS_SHOWN = 10;  // Arcturus's NewsList: ORDER BY id DESC LIMIT 10
constexpr char NEWS_SEP = '\x1f';  // between a news entry's fields (scripts/load_settings.py)

// "yyyy-MM-dd HH:mm" in UTC as Unix seconds; false when the text is not such a date.
bool parse_date(std::string_view text, int64_t& out) {
    const std::string s(text);
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, used = 0;
    if (std::sscanf(s.c_str(), "%d-%d-%d %d:%d%n", &y, &mo, &d, &h, &mi, &used) != 5 || size_t(used) != s.size()) return false;
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) return false;
    out = dates::days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60;
    return true;
}

// One hotel_view:news entry; false when it is not one.
bool read_news(std::string_view entry, NewsArticle& out) {
    std::string_view fields[7];
    for (size_t i = 0; i < 7; i++) {
        const size_t sep = entry.find(NEWS_SEP);
        if ((sep == std::string_view::npos) != (i == 6)) return false;
        fields[i] = entry.substr(0, sep);
        if (sep != std::string_view::npos) entry.remove_prefix(sep + 1);
    }
    int id = 0;
    if (std::sscanf(std::string(fields[0]).c_str(), "%d", &id) != 1) return false;
    out = {id, fields[1], fields[2], fields[3], fields[4] == "1" ? 1 : 0, fields[5], fields[6]};
    return true;
}

}  // namespace

bool on_seconds_until(Hotel&, Connection& c, Reader& r) {
    const std::string_view date = r.str();
    if (!r.ok()) return false;
    int64_t at = 0;
    if (!parse_date(date, at)) return true;
    const int64_t left = std::clamp<int64_t>(at - core::unix_now_s(), 0, INT32_MAX);
    return send(c, SecondsUntilComposer{date, int32_t(left)}), true;
}

bool on_current_timing_code(Hotel&, Connection& c, Reader& r) {
    const std::string_view data = r.str();
    if (!r.ok()) return false;
    // Where Java's split leaves nothing, Arcturus's index is out of bounds and nothing is sent.
    if (data.find(';') != std::string_view::npos) {
        const std::vector<std::string_view> parts = catalog::java_split(data, ";");
        if (parts.empty()) return true;
        if (parts[0].find(',') == std::string_view::npos) return send(c, CurrentTimingCodeComposer{data, parts[0]}), true;
        const std::vector<std::string_view> fields = catalog::java_split(parts[0], ",");
        if (!fields.empty()) send(c, CurrentTimingCodeComposer{parts[0], fields.back()});
        return true;
    }
    const std::vector<std::string_view> fields = catalog::java_split(data, ",");
    if (!fields.empty()) send(c, CurrentTimingCodeComposer{data, fields.back()});
    return true;
}

bool on_limited_offer_appearing_next(Hotel& h, Connection& c, Reader&) {
    with_settings(h, *c.user,
                  {"hotel.view.ltdcountdown.enabled", "hotel.view.ltdcountdown.timestamp", "hotel.view.ltdcountdown.itemid",
                   "hotel.view.ltdcountdown.pageid", "hotel.view.ltdcountdown.itemname"},
                  [](Hotel&, User& u, const Settings& s) {
                      if (!s.boolean("hotel.view.ltdcountdown.enabled", true)) return;
                      const int64_t left =
                          std::clamp<int64_t>(s.i32("hotel.view.ltdcountdown.timestamp", 1519496132) - core::unix_now_s(), -1, INT32_MAX);
                      const bool shown = left <= 0;
                      // Arcturus's handler passes the item where its composer takes the page, and the page where it takes the item.
                      send_to(u, LimitedOfferAppearingNextComposer{int32_t(left),
                                                                   shown ? s.i32("hotel.view.ltdcountdown.itemid", 10388) : -1,
                                                                   shown ? s.i32("hotel.view.ltdcountdown.pageid", 13) : -1,
                                                                   shown ? s.str("hotel.view.ltdcountdown.itemname", "trophy_netsafety_0") : ""});
                  });
    return true;
}

// [str reward]: Arcturus's HotelViewRequestBadgeRewardEvent: the settings' hotelview.badgereward.<reward>.badge and .enabled, empty
// and off when there are none.
bool on_badge_button(Hotel& h, Connection& c, Reader& r) {
    const std::string reward(r.str());
    if (!r.ok()) return false;
    if (reward.size() > MAX_REWARD_NAME) return true;
    const std::string badge = "hotelview.badgereward." + reward + ".badge", enabled = "hotelview.badgereward." + reward + ".enabled";
    with_settings(h, *c.user, {badge, enabled}, [badge, enabled](Hotel&, User& u, const Settings& s) {
        send_to(u, BadgeButtonComposer{std::string(s.str(badge, "")), s.boolean(enabled, false)});
    });
    return true;
}

bool on_promo_articles(Hotel& h, Connection& c, Reader&) {
    send(c, CurrentTimingCodeComposer{"2013-05-08 13:0", "gamesmaker"});
    send(c, HallOfFameComposer{"xmasRoomComp"});
    const auto deliver = [](User& u, core::redis::Result* res) {
        std::vector<NewsArticle> news;
        if (res && res->ok && !res->replies.empty())
            for (const core::resp::Reply& entry : res->replies[0].items)
                if (NewsArticle n; entry.is_bulk() && read_news(entry.str, n) && news.size() < NEWS_SHOWN) news.push_back(n);
        send_to(u, PromoArticlesComposer{news});
    };
    const bool queued = query_for(h, *c.user, {{"LRANGE", "hotel_view:news", "0", std::to_string(NEWS_SHOWN - 1)}},
                                  [deliver](Hotel&, User& u, core::redis::Result& res) { deliver(u, &res); });
    if (!queued) deliver(*c.user, nullptr);
    return true;
}

bool on_bonus_rare_info(Hotel& h, Connection& c, Reader&) {
    with_settings(h, *c.user,
                  {"hotelview.promotional.reward.name", "hotelview.promotional.reward.id", "hotelview.promotional.points",
                   "hotelview.promotional.points.type"},
                  [](Hotel&, User& u, const Settings& s) {
                      const int32_t points = s.i32("hotelview.promotional.points", 100);
                      const int32_t have = u.currency(s.i32("hotelview.promotional.points.type", 5));
                      send_to(u, BonusRareInfoComposer{s.str("hotelview.promotional.reward.name", "bonusbag20_2"),
                                                       s.i32("hotelview.promotional.reward.id", 11043), points,
                                                       std::max<int32_t>(points - have, 0)});
                  });
    return true;
}

void route_hotel_view(Router& router) {
    namespace in = packets::in;
    router.add(in::GET_SECONDS_UNTIL, on_seconds_until);
    router.add(in::GET_CURRENT_TIMING_CODE, on_current_timing_code);
    router.add(in::GET_LIMITED_OFFER_APPEARING_NEXT, on_limited_offer_appearing_next);
    router.add(in::GET_PROMO_ARTICLES, on_promo_articles);
    router.add(in::GET_BADGE_BUTTON, on_badge_button);
    router.add(in::GET_BONUS_RARE_INFO, on_bonus_rare_info);
}

}  // namespace hotel
