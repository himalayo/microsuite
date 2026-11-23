#include "hotel/catalog/pages.hpp"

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
#include "hotel/protocol/codec.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "catalog";

using core::resp::Reply;

const Reply NONE;  // an index or list with nothing in it

bool has_club(const User& u) { return u.inventory.club.active(core::now_us() / core::US_PER_S); }

void send_index(User& u, const Reply& chunks, const std::string& mode) {
    Connection* c = connection_of(u);
    if (!c) return;
    const catalog::IndexView index{chunks, u.rank().id, has_club(u)};
    if (!send(*c, CatalogPagesListComposer{index, allowed(u.rank().catalog_ids, false), mode}))
        LOGW(TAG, "CatalogPagesList of %u pages for user %ld not sent", unsigned(index.size()), long(u.id));
}

void send_page(User& u, int32_t page_id, const std::string& mode, int32_t offer_id, const catalog::Page& page,
               const core::redis::Result& res, Sold sold) {
    Connection* c = connection_of(u);
    if (!c) return;
    const std::string_view featured = res.replies[2].is_bulk() ? std::string_view(res.replies[2].str) : std::string_view{};
    if (!send(*c, CatalogPageComposer{page_id, mode, page, res.replies[1], std::move(sold), featured, offer_id, int64_t(std::time(nullptr))}))
        LOGW(TAG, "catalog page %ld for user %ld not sent", long(page_id), long(u.id));
}

// The comma-separated ints of a field; those that do not parse are left out.
std::vector<int32_t> ints_of(std::string_view s) {
    std::vector<int32_t> out;
    for (std::string_view part : catalog::java_split(s, ","))
        if (const auto v = catalog::Fields(part).next_i32()) out.push_back(*v);
    return out;
}

}  // namespace

bool on_catalog_mode(Hotel& h, Connection& c, Reader& r) {
    std::string mode(r.str());
    if (!c.authed) return true;
    send(c, CatalogModeComposer{text::iequals(mode, "normal") ? 0 : 1});
    const std::string last = std::to_string(catalog::max_chunks() - 1);
    std::vector<core::redis::Command> commands = {{"LRANGE", catalog::INDEX_KEY, "0", last}, {"LLEN", catalog::INDEX_KEY}};
    const bool queued = query_for(h, *c.user, std::move(commands), [mode](Hotel&, User& u, core::redis::Result& res) {
        if (!res.ok) LOGW(TAG, "Redis unavailable: an empty catalog for user %ld", long(u.id));
        if (res.ok && res.replies[1].integer > int64_t(catalog::max_chunks()))
            LOGW(TAG, "catalog:index has %lld chunks: only the pages in the first %u are shown", (long long)res.replies[1].integer,
                 unsigned(catalog::max_chunks()));
        send_index(u, res.ok ? res.replies[0] : NONE, mode);  // both lvalues: the reply is not copied
    });
    if (!queued) {
        LOGW(TAG, "Redis queue full: an empty catalog for user %ld", long(c.user->id));
        send_index(*c.user, NONE, mode);
    }
    return true;
}

bool on_catalog_page(Hotel& h, Connection& c, Reader& r) {
    const int32_t page_id = r.i32(), offer_id = r.i32();
    std::string mode(r.str());
    if (!c.authed || page_id <= 0) return true;
    std::vector<core::redis::Command> commands = {{"HGETALL", catalog::page_key(page_id)},
                                                  {"LRANGE", catalog::offers_key(page_id), "0", std::to_string(catalog::max_chunks() - 1)},
                                                  {"GET", catalog::FEATURED_KEY},
                                                  {"LLEN", catalog::offers_key(page_id)}};
    const bool queued = query_for(h, *c.user, std::move(commands), [page_id, offer_id, mode](Hotel& h, User& u, core::redis::Result& res) {
        if (!res.ok) {
            LOGW(TAG, "Redis unavailable: catalog page %ld for user %ld not sent", long(page_id), long(u.id));
            return;
        }
        const std::optional<catalog::Page> page = catalog::Page::parse(res.replies[0]);
        if (!page) return;  // no such page
        if (res.replies[3].integer > int64_t(catalog::max_chunks()))
            LOGW(TAG, "catalog page %ld has %lld chunks of offers: only those in the first %u are shown", long(page_id),
                 (long long)res.replies[3].integer, unsigned(catalog::max_chunks()));        if (page->min_rank > u.rank().id || !page->enabled) {
            if (!page->visible) LOGW(TAG, "user %ld asked for catalog page %ld, which they may not see", long(u.id), long(page_id));
            return;
        }
        // The limited editions' sales, which change as they sell, are in catalog:sold: one more round trip, for a page that has any.
        core::redis::Command sold = {"HMGET", catalog::SOLD_KEY};
        catalog::for_each_line(res.replies[1], [&sold](std::string_view line) {
            if (const auto o = catalog::Offer::parse(line); o && o->limited()) sold.push_back(std::to_string(o->id));
        });
        if (sold.size() == 2) return send_page(u, page_id, mode, offer_id, *page, res, {});
        auto held = std::make_shared<std::pair<core::redis::Result, catalog::Page>>(std::move(res), *page);
        const bool queued = query_for(h, u, {sold}, [page_id, offer_id, mode, held, sold](Hotel&, User& u, core::redis::Result& counts) {
            Sold by_id;
            const Reply* values = counts.ok && counts.replies[0].type == Reply::Type::Array ? &counts.replies[0] : nullptr;
            for (size_t i = 2; i < sold.size(); i++) {
                const Reply* v = values && i - 2 < values->items.size() ? &values->items[i - 2] : nullptr;
                const auto n = v && v->is_bulk() ? catalog::Fields(v->str).next_i32() : std::nullopt;
                by_id.emplace_back(catalog::Fields(sold[i]).next_i32().value_or(0), n.value_or(0));
            }
            if (!counts.ok) LOGW(TAG, "Redis unavailable: catalog page %ld with no limited editions sold", long(page_id));
            send_page(u, page_id, mode, offer_id, held->second, held->first, std::move(by_id));
        });
        if (!queued) {
            LOGW(TAG, "Redis queue full: catalog page %ld with no limited editions sold", long(page_id));
            send_page(u, page_id, mode, offer_id, held->second, held->first, {});
        }
    });
    if (!queued) LOGW(TAG, "Redis queue full: catalog page %ld for user %ld not sent", long(page_id), long(c.user->id));
    return true;
}

bool on_gift_configuration(Hotel& h, Connection& c) {
    if (!c.authed) return true;
    const bool queued = query_for(h, *c.user, {{"HMGET", catalog::GIFTS_KEY, "wrappers", "boxes"}}, [](Hotel&, User& u, core::redis::Result& res) {
        Connection* conn = connection_of(u);
        if (!conn) return;
        std::vector<int32_t> wrappers, boxes;
        if (res.ok && res.replies[0].type == Reply::Type::Array && res.replies[0].items.size() == 2) {
            wrappers = ints_of(res.replies[0].items[0].str);
            boxes = ints_of(res.replies[0].items[1].str);
        }
        send(*conn, GiftConfigurationComposer{std::move(wrappers), std::move(boxes)});
    });
    if (!queued) send(c, GiftConfigurationComposer{{}, {}});
    return true;
}

bool on_discount(Connection& c) { return !c.authed || send(c, DiscountComposer{}); }

}  // namespace hotel
