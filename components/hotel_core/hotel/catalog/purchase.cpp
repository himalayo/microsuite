#include "hotel/users/effects.hpp"
#include "hotel/catalog/purchase.hpp"

#include <algorithm>
#include <ctime>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/catalog/catalog.hpp"
#include "hotel/catalog/composers.hpp"
#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "purchase";

using catalog::Offer;
using catalog::Product;
using core::resp::Reply;

constexpr size_t PURCHASE_LOG_MAX = 64;
constexpr int64_t DAY_S = 86400;

// emulator_texts of the base database.
constexpr const char* INVENTORY_FULL =
    "You've reached the inventory limit. Move furniture out of your inventory before buying more!";
constexpr const char* LTD_DAILY_TOTAL_TEXT =
    "You cannot purchase any limited furniture as you have reached the limited of %limit% for today. Come back tomorrow.";
constexpr const char* LTD_DAILY_ITEM_TEXT =
    "You cannot purchase any limited %itemname% for today as you have reached the limt of %limit%. Come back tomorrow.";

// Counts a limited edition sold, in Redis, at most once for each sale: a pipeline may run twice (core/redis.hpp), so the number a
// sale got is kept under its own key for a while, and running it again gives that number back. 0 when all stack are sold.
constexpr const char* SELL_LIMITED = R"(local n = redis.call('GET', KEYS[2])
if n then return tonumber(n) end
n = redis.call('HINCRBY', KEYS[1], ARGV[1], 1)
if n > tonumber(ARGV[2]) then
  redis.call('HINCRBY', KEYS[1], ARGV[1], -1)
  n = 0
end
redis.call('SET', KEYS[2], n, 'EX', 600)
return n)";

std::string replace_all(std::string s, std::string_view what, std::string_view with) {
    for (size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + with.size())) s.replace(at, what.size(), with);
    return s;
}

std::string sale_token() {
    uint8_t b[12];
    platform::random_bytes(b);
    static constexpr char HEX[] = "0123456789abcdef";
    std::string s;
    for (uint8_t x : b) s += HEX[x >> 4], s += HEX[x & 15];
    return s;
}

// What buying a product gives, by CatalogManager.purchaseItem's branches.
enum class Gives { Furniture, Teleports, Trophy, Badge, Effect, Unsupported };

Gives gives(const Product& p) {
    if (p.type == 'r' || p.name.starts_with("rentable_bot_") || p.name.starts_with("bot_")) return Gives::Unsupported;  // bots
    if (p.type == 'e') return Gives::Effect;
    if (text::istarts_with(p.name, "a0 pet")) return Gives::Unsupported;  // pets
    if (p.type == 'b') return Gives::Badge;
    if (p.interaction == "guild_furni" || p.interaction == "guild_gate" || p.interaction == "guild_forum" ||
        p.interaction == "musicdisc")
        return Gives::Unsupported;  // groups, and the sound tracks a disc needs
    if (p.interaction == "teleport" || p.interaction == "teleporttile") return Gives::Teleports;  // a pair
    if (p.interaction == "trophy" || p.interaction == "badge_display") return Gives::Trophy;
    return Gives::Furniture;
}

// The furniture one of the offer gives, teleports in pairs.
int64_t furniture_of(const Offer& o) {
    int64_t n = 0;
    for (const Product& pr : o.products) {
        const Gives g = gives(pr);
        if (g == Gives::Furniture || g == Gives::Trophy) n += std::max<int64_t>(0, pr.amount);
        if (g == Gives::Teleports) n += 2 * int64_t(std::max<int64_t>(0, pr.amount));
    }
    return n;
}

bool layout_sold_here(std::string_view layout) {
    for (const char* no : {"club_buy", "vip_buy", "room_bundle", "recent_purchases", "bots", "pets"})
        if (layout == no) return false;
    return true;
}

int32_t bought_today(const User& u, int64_t now_s, int32_t offer_id) {
    return int32_t(std::ranges::count_if(u.catalog.purchase_log, [&](const auto& e) {
        return now_s - e.second < DAY_S && (offer_id == 0 || e.first == offer_id);
    }));
}

// A purchase between checking it and Redis's answer: the offer's line is held for the views into it.
struct Pending {
    std::string value;  // catalog:offer's
    catalog::PurchaseEntry entry;
    int32_t count = 1;
    std::string extradata;
    int64_t credits = 0, points = 0;
};

void fail(Connection& c, int32_t code) { send(c, AlertPurchaseFailedComposer{code}); }
void unavailable(Connection& c, int32_t code) { send(c, AlertPurchaseUnavailableComposer{code}); }

// "name<TAB>day-month-year<TAB>text": a trophy's inscription, as Arcturus writes it, without its word filter.
std::string inscription(const User& u, std::string_view text) {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    std::string body(text::cut_chars(text, TROPHY_TEXT_MAX));
    std::erase(body, '\t');
    return u.username() + '\t' + std::to_string(tm.tm_mday) + '-' + std::to_string(tm.tm_mon + 1) + '-' +
           std::to_string(tm.tm_year + 1900) + '\t' + body;
}

// Pays and gives: the rest of purchaseItem, once everything is known to be possible. number: the limited edition's, or 0.
void complete(User& u, Connection& c, Pending& p, int32_t number) {
    const Offer& o = p.entry.offer;
    const int64_t now_s = core::now_us() / core::US_PER_S;
    // Room for what it gives may have gone while Redis answered.
    const int64_t furniture = furniture_of(o);
    const bool free_credits = allowed(u.rank().infinite_credits, false), free_points = allowed(u.rank().infinite_points, false);
    if (int64_t(u.inventory.items.size()) + furniture * p.count > int64_t(core::MAX_INVENTORY_ITEMS) ||
        (p.credits > 0 && u.credits() < p.credits && !free_credits) ||
        (p.points > 0 && u.currency(o.points_type) < p.points && !free_points)) {
        LOGW(TAG, "user %ld: purchase of offer %ld no longer possible once Redis answered", long(u.id), long(o.id));
        if (number) LOGW(TAG, "limited edition %ld of offer %ld sold to nobody", long(number), long(o.id));
        return fail(c, AlertPurchaseFailedComposer::SERVER_ERROR);
    }

    if (p.credits > 0 && !free_credits) {
        u.set_credits(int32_t(u.credits() - p.credits));
        send(c, UserCreditsComposer{u});
    }
    if (p.points > 0 && !free_points) {
        const int32_t balance = u.add_currency(o.points_type, int32_t(-p.points));
        send(c, UserPointsComposer{balance, int32_t(-p.points), o.points_type});
    }

    std::vector<int32_t> items;
    std::vector<std::string> badges;
    for (int32_t i = 0; i < p.count; i++) {
        if (u.catalog.purchase_log.size() >= PURCHASE_LOG_MAX) u.catalog.purchase_log.erase(u.catalog.purchase_log.begin());
        u.catalog.purchase_log.emplace_back(o.id, now_s);
        for (const Product& pr : o.products) {
            for (int32_t k = 0; k < pr.amount; k++) {
                switch (gives(pr)) {
                    case Gives::Effect: {
                        const int32_t effect = u.gender() == "F" ? pr.effect_female : pr.effect_male;
                        if (effect > 0) add_effect(u, effect);
                        break;
                    }
                    case Gives::Badge:
                        if (!u.inventory.badges.find(pr.name) && std::ranges::find(badges, pr.name) == badges.end())
                            badges.emplace_back(pr.name);
                        break;
                    case Gives::Trophy: {
                        std::string_view text = p.extradata;
                        if (pr.interaction == "badge_display" && !u.inventory.badges.find(p.extradata)) {
                            LOGW(TAG, "user %ld bought a badge display with badge %.*s, which they do not have", long(u.id),
                                 int(text.size()), text.data());
                            text = "UMAD";
                        }
                        if (const auto* it = u.inventory.items.add(pr.definition_id, inscription(u, text), number, o.limited_stack))
                            items.push_back(it->id);
                        break;
                    }
                    case Gives::Teleports:
                    case Gives::Furniture:
                        for (int t = gives(pr) == Gives::Teleports ? 2 : 1; t > 0; t--)
                            if (const auto* it = u.inventory.items.add(pr.definition_id, p.extradata, number, o.limited_stack))
                                items.push_back(it->id);
                        break;
                    case Gives::Unsupported: break;  // refused before
                }
            }
        }
    }
    std::vector<int32_t> badge_ids;
    for (std::string& code : badges) {
        const inventory::Badge& b = u.inventory.badges.add(std::move(code));
        send(c, AddUserBadgeComposer{b});
        badge_ids.push_back(b.id);
    }
    if (!items.empty()) send(c, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, items});
    if (!badge_ids.empty()) send(c, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_BADGE, badge_ids});
    send(c, PurchaseOKComposer{o, number});
    send(c, InventoryRefreshComposer{});
}

// purchaseItem, from its checks to paying: what can be refused without Redis is refused here.
void purchase(Hotel& h, User& u, Connection& c, std::shared_ptr<Pending> p) {
    const Offer& o = p->entry.offer;
    const int64_t now_s = core::now_us() / core::US_PER_S;
    if (o.club_only && !u.inventory.club.active(now_s)) return unavailable(c, AlertPurchaseUnavailableComposer::REQUIRES_CLUB);
    if (p->count <= 0) return unavailable(c, AlertPurchaseUnavailableComposer::ILLEGAL);
    if (o.limited()) {
        p->count = 1;
        if (bought_today(u, now_s, 0) >= LTD_DAILY_TOTAL) {
            send(c, GenericAlertComposer{replace_all(LTD_DAILY_TOTAL_TEXT, "%limit%", std::to_string(LTD_DAILY_TOTAL))});
            return;
        }
        if (bought_today(u, now_s, o.id) >= LTD_DAILY_ITEM) {
            std::string text = replace_all(LTD_DAILY_ITEM_TEXT, "%limit%", std::to_string(LTD_DAILY_ITEM));
            send(c, GenericAlertComposer{replace_all(std::move(text), "%itemname%", o.products.empty() ? o.name : o.products[0].name)});
            return;
        }
    }
    if (p->count > 1) {
        if (p->count == o.amount) {
            p->count = 1;
        } else if (int64_t(p->count) * o.amount > Discount::MAXIMUM_ALLOWED_ITEMS) {
            send(c, GenericAlertComposer{"Whoops! You tried to buy this " + std::to_string(int64_t(p->count) * o.amount) +
                                         " times. This must've been a mistake."});
            return unavailable(c, AlertPurchaseUnavailableComposer::ILLEGAL);
        }
    }
    if (p->count > 1 && !o.bulk) {
        LOGW(TAG, "user %ld tried to buy %ld of offer %ld, which is not sold many at once", long(u.id), long(p->count), long(o.id));
        return unavailable(c, AlertPurchaseUnavailableComposer::ILLEGAL);
    }

    bool all_badges_owned = !o.products.empty();
    for (const Product& pr : o.products) {
        const Gives g = gives(pr);
        if (g == Gives::Unsupported) {
            LOGI(TAG, "offer %ld gives %.*s, which the hotel cannot", long(o.id), int(pr.name.size()), pr.name.data());
            return fail(c, AlertPurchaseFailedComposer::SERVER_ERROR);
        }
        if (pr.amount < 0 || pr.amount > Discount::MAXIMUM_ALLOWED_ITEMS) {  // not what load_catalog.py writes for any offer
            LOGW(TAG, "offer %ld gives %ld of %.*s", long(o.id), long(pr.amount), int(pr.name.size()), pr.name.data());
            return fail(c, AlertPurchaseFailedComposer::SERVER_ERROR);
        }
        if (g != Gives::Badge || !u.inventory.badges.find(pr.name)) all_badges_owned = false;
    }
    if (int64_t(u.inventory.items.size()) + furniture_of(o) * p->count > int64_t(core::MAX_INVENTORY_ITEMS)) {
        fail(c, AlertPurchaseFailedComposer::SERVER_ERROR);
        send(c, GenericAlertComposer{INVENTORY_FULL});
        return;
    }

    p->credits = discounted_price(o.credits, p->count, o.bulk);
    p->points = discounted_price(o.points, p->count, o.bulk);
    // As Arcturus, nothing is sent when the user cannot pay: the client checks before it asks.
    if (p->credits > 0 && u.credits() < p->credits && !allowed(u.rank().infinite_credits, false)) return;
    if (p->points > 0 && u.currency(o.points_type) < p->points && !allowed(u.rank().infinite_points, false)) return;
    if (all_badges_owned && o.products.size() == 1) return fail(c, AlertPurchaseFailedComposer::ALREADY_HAVE_BADGE);

    if (!o.limited()) return complete(u, c, *p, 0);
    const std::string token = "catalog:sale:" + sale_token();
    u.catalog.purchasing = true;
    const bool queued = query_for(h, u, {{"EVAL", SELL_LIMITED, "2", catalog::SOLD_KEY, token, std::to_string(o.id),
                                          std::to_string(o.limited_stack)}},
                                  [p](Hotel&, User& u, core::redis::Result& res) {
                                      u.catalog.purchasing = false;
                                      Connection* c = connection_of(u);
                                      const Reply* n = res.ok ? &res.replies[0] : nullptr;
                                      if (!n || n->type != Reply::Type::Integer || n->integer < 0 || n->integer > INT32_MAX) {
                                          LOGW(TAG, "limited edition of offer %ld not sold: Redis unavailable or confused",
                                               long(p->entry.offer.id));
                                          if (c) fail(*c, AlertPurchaseFailedComposer::SERVER_ERROR);
                                          return;
                                      }
                                      if (!c) {
                                          if (n->integer) LOGW(TAG, "limited edition %ld of offer %ld sold to nobody: gone offline",
                                                               long(n->integer), long(p->entry.offer.id));
                                          return;
                                      }
                                      if (n->integer == 0) return (void)send(*c, AlertLimitedSoldOutComposer{});
                                      complete(u, *c, *p, int32_t(n->integer));
                                  });
    if (!queued) {
        u.catalog.purchasing = false;
        fail(c, AlertPurchaseFailedComposer::SERVER_ERROR);
    }
}

}  // namespace

int64_t discounted_price(int32_t price, int32_t count, bool bulk) {
    if (!bulk) return int64_t(price) * count;
    const int32_t basic = count / Discount::BATCH_SIZE;
    int32_t bonus = 0;
    if (basic >= Discount::MINIMUM_FOR_BONUS) {
        if (count % Discount::BATCH_SIZE == Discount::BATCH_SIZE - 1) bonus = 1;
        bonus += basic - Discount::MINIMUM_FOR_BONUS;
    }
    int32_t additional = 0;
    for (int32_t threshold : Discount::ADDITIONAL_THRESHOLDS)
        if (count >= threshold) additional++;
    const int64_t free = int64_t(basic) * Discount::AMOUNT_PER_BATCH + bonus + additional;
    return std::max<int64_t>(0, int64_t(price) * (count - free));
}

bool on_catalog_buy(Hotel& h, Connection& c, Reader& r) {
    const int32_t page_id = r.i32(), offer_id = r.i32();
    std::string extradata(r.str());
    const int32_t count = r.i32();
    if (!r.ok()) return true;
    User& u = *c.user;
    const int64_t now_s = core::now_us() / core::US_PER_S;
    if (now_s - u.catalog.last_purchase_s < PURCHASE_COOLDOWN_S && u.catalog.last_purchase_s != 0) {
        fail(c, AlertPurchaseFailedComposer::SERVER_ERROR);
        return true;
    }
    u.catalog.last_purchase_s = now_s;
    if (u.inventory.items.full()) {
        fail(c, AlertPurchaseFailedComposer::SERVER_ERROR);
        send(c, GenericAlertComposer{INVENTORY_FULL});
        return true;
    }
    if (u.catalog.purchasing) {
        fail(c, AlertPurchaseFailedComposer::SERVER_ERROR);
        return true;
    }
    // -1 and -12345678: an offer bought by its offer_id, from wherever it is (catalog:offer's "-1:" fields).
    const std::string field = (page_id == -1 || page_id == -12345678 ? std::string("-1") : std::to_string(page_id)) + ":" +
                              std::to_string(offer_id);
    u.catalog.purchasing = true;
    const bool queued = query_for(h, u, {{"HGET", catalog::OFFER_KEY, field}},
                                  [page_id, extradata = std::move(extradata), count](Hotel& h, User& u, core::redis::Result& res) mutable {
        u.catalog.purchasing = false;
        Connection* c = connection_of(u);
        if (!c) return;
        if (!res.ok) {
            LOGW(TAG, "Redis unavailable: user %ld's purchase failed", long(u.id));
            return fail(*c, AlertPurchaseFailedComposer::SERVER_ERROR);
        }
        if (!res.replies[0].is_bulk()) return fail(*c, AlertPurchaseFailedComposer::SERVER_ERROR);  // not on that page
        auto p = std::make_shared<Pending>();
        p->value = std::move(res.replies[0].str);
        std::optional<catalog::PurchaseEntry> entry = catalog::PurchaseEntry::parse(p->value);
        if (!entry) {
            LOGW(TAG, "an offer of page %ld in catalog:offer does not parse", long(page_id));
            return fail(*c, AlertPurchaseFailedComposer::SERVER_ERROR);
        }
        p->entry = std::move(*entry);
        p->count = count;
        p->extradata = std::move(extradata);
        if (p->entry.page_layout == "club_gift") return fail(*c, AlertPurchaseFailedComposer::SERVER_ERROR);
        if (p->entry.page_min_rank > u.rank().id) return unavailable(*c, AlertPurchaseUnavailableComposer::ILLEGAL);
        if (!layout_sold_here(p->entry.page_layout)) {
            LOGI(TAG, "offer %ld is on a %.*s page, which the hotel does not sell from", long(p->entry.offer.id),
                 int(p->entry.page_layout.size()), p->entry.page_layout.data());
            return fail(*c, AlertPurchaseFailedComposer::SERVER_ERROR);
        }
        purchase(h, u, *c, std::move(p));
    });
    if (!queued) {
        u.catalog.purchasing = false;
        fail(c, AlertPurchaseFailedComposer::SERVER_ERROR);
    }
    return true;
}

}  // namespace hotel
