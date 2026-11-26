// The catalog's packets, as Arcturus's composers write them. The index and a page are written from the Redis replies that hold them
// (hotel/catalog/catalog.hpp), which must outlive the composer.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/resp.hpp"
#include "hotel/catalog/catalog.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"

namespace hotel {

class CatalogModeComposer : public Composer {
public:
    explicit CatalogModeComposer(int32_t mode) : Composer(packets::out::CATALOG_MODE), mode_(mode) {}

protected:
    void body(Writer& w) const override { w.i32(mode_); }

private:
    int32_t mode_;
};

// The page tree: the root, then each page the user sees with its children after it. ids: the page's id after each caption
// (acc_catalog_ids).
class CatalogPagesListComposer : public Composer {
public:
    CatalogPagesListComposer(const catalog::IndexView& index, bool ids, std::string mode)
        : Composer(packets::out::CATALOG_PAGES_LIST), index_(index), ids_(ids), mode_(std::move(mode)) {}

protected:
    void body(Writer& w) const override {
        w.boolean(true).i32(0).i32(-1).str("root").str("").i32(0).i32(index_.top());
        index_.for_each([&](const catalog::IndexEntry& e, int32_t children) {
            w.boolean(e.visible).i32(e.icon_image).i32(e.enabled ? e.id : -1).str(e.caption_save);
            if (ids_) {
                std::string caption(e.caption);
                caption += " (" + std::to_string(e.id) + ")";
                w.str(caption);
            } else {
                w.str(e.caption);
            }
            const std::vector<std::string_view> offers = catalog::java_split(e.offer_ids, ",");
            const bool none = offers.size() == 1 && offers[0].empty();
            w.i32(none ? 0 : int32_t(offers.size()));
            if (!none)
                for (std::string_view o : offers) w.i32(catalog::Fields(o).next_i32().value_or(0));
            w.i32(children);
        });
        w.boolean(false).str(mode_);
    }

private:
    const catalog::IndexView& index_;
    bool ids_;
    std::string mode_;
};

// A limited edition offer's sales so far, by offer id.
using Sold = std::vector<std::pair<int32_t, int32_t>>;

inline int32_t sold_of(const Sold& sold, int32_t offer_id) {
    for (const auto& [id, n] : sold)
        if (id == offer_id) return n;
    return 0;
}

// A page: its layout, its offers (the lines of offers, a chunked list), and on the front page the featured slots (featured, the
// lines of catalog:featured). now_s: Unix time, which a slot's expiry is sent against.
class CatalogPageComposer : public Composer {
public:
    CatalogPageComposer(int32_t page_id, std::string mode, const catalog::Page& page, const core::resp::Reply& offers, Sold sold,
                        std::string_view featured, int32_t offer_id, int64_t now_s)
        : Composer(packets::out::CATALOG_PAGE), page_id_(page_id), mode_(std::move(mode)), page_(page), offers_(offers),
          sold_(std::move(sold)), featured_(featured), offer_id_(offer_id), now_s_(now_s) {
        catalog::for_each_line(offers_, [this](std::string_view line) { count_ += catalog::Offer::parse(line).has_value(); });
    }

protected:
    void body(Writer& w) const override {
        w.i32(page_id_).str(mode_);
        catalog::write_layout(w, page_);
        w.i32(count_);
        catalog::for_each_line(offers_, [&](std::string_view line) {
            if (const std::optional<catalog::Offer> o = catalog::Offer::parse(line)) catalog::write_offer(w, *o, sold_of(sold_, o->id));
        });
        w.i32(offer_id_).boolean(false);  // acceptSeasonCurrencyAsCredits
        if (!page_.frontpage()) return;
        std::vector<catalog::Featured> slots;
        for (std::string_view line : catalog::java_split(featured_, "\n"))
            if (const auto f = catalog::Featured::parse(line)) slots.push_back(*f);
        w.i32(int32_t(slots.size()));
        for (const catalog::Featured& f : slots) {
            w.i32(f.slot).str(f.caption).str(f.image).i32(f.type);
            if (f.type == 1)
                w.i32(catalog::Fields(f.value).next_i32().value_or(0));
            else
                w.str(f.value);
            w.i32(int32_t(now_s_ - f.expire));  // as Arcturus: now less the expiry
        }
    }

private:
    int32_t page_id_;
    std::string mode_;
    const catalog::Page& page_;
    const core::resp::Reply& offers_;
    Sold sold_;
    std::string_view featured_;
    int32_t offer_id_;
    int64_t now_s_;
    int32_t count_ = 0;
};

// The offer bought, as on its page. sold: the limited editions sold, this one included.
class PurchaseOKComposer : public Composer {
public:
    PurchaseOKComposer(const catalog::Offer& offer, int32_t sold) : Composer(packets::out::PURCHASE_OK), offer_(offer), sold_(sold) {}

protected:
    void body(Writer& w) const override { catalog::write_offer(w, offer_, sold_, false); }

private:
    const catalog::Offer& offer_;
    int32_t sold_;
};

class AlertPurchaseFailedComposer : public Composer {
public:
    static constexpr int32_t SERVER_ERROR = 0;
    static constexpr int32_t ALREADY_HAVE_BADGE = 1;
    explicit AlertPurchaseFailedComposer(int32_t error) : Composer(packets::out::ALERT_PURCHASE_FAILED), error_(error) {}

protected:
    void body(Writer& w) const override { w.i32(error_); }

private:
    int32_t error_;
};

class AlertPurchaseUnavailableComposer : public Composer {
public:
    static constexpr int32_t ILLEGAL = 0;
    static constexpr int32_t REQUIRES_CLUB = 1;
    explicit AlertPurchaseUnavailableComposer(int32_t code) : Composer(packets::out::ALERT_PURCHASE_UNAVAILABLE), code_(code) {}

protected:
    void body(Writer& w) const override { w.i32(code_); }

private:
    int32_t code_;
};

class AlertLimitedSoldOutComposer : public Composer {
public:
    AlertLimitedSoldOutComposer() : Composer(packets::out::ALERT_LIMITED_SOLD_OUT) {}
};

// A message box: Arcturus's habbo.alert.
class GenericAlertComposer : public Composer {
public:
    explicit GenericAlertComposer(std::string message) : Composer(packets::out::GENERIC_ALERT), message_(std::move(message)) {}

protected:
    void body(Writer& w) const override { w.str(message_); }

private:
    std::string message_;
};

// The discount for buying many of an offer at once, as purchases are priced (hotel/catalog/purchase.hpp).
struct Discount {
    static constexpr int32_t MAXIMUM_ALLOWED_ITEMS = 100;
    static constexpr int32_t BATCH_SIZE = 6;
    static constexpr int32_t AMOUNT_PER_BATCH = 1;
    static constexpr int32_t MINIMUM_FOR_BONUS = 1;
    static constexpr int32_t ADDITIONAL_THRESHOLDS[] = {40, 99};
};

class DiscountComposer : public Composer {
public:
    DiscountComposer() : Composer(packets::out::DISCOUNT) {}

protected:
    void body(Writer& w) const override {
        w.i32(Discount::MAXIMUM_ALLOWED_ITEMS).i32(Discount::BATCH_SIZE).i32(Discount::AMOUNT_PER_BATCH).i32(Discount::MINIMUM_FOR_BONUS);
        w.i32(int32_t(std::size(Discount::ADDITIONAL_THRESHOLDS)));
        for (int32_t t : Discount::ADDITIONAL_THRESHOLDS) w.i32(t);
    }
};

// What gifts may be wrapped in: the wrappers' and boxes' sprite ids (catalog:gifts), and Arcturus's box and ribbon types.
class GiftConfigurationComposer : public Composer {
public:
    static constexpr int32_t SPECIAL_PRICE = 10;  // hotel.gifts.special.price in the base database
    static constexpr int32_t BOX_TYPES[] = {0, 1, 2, 3, 4, 5, 6, 8};
    static constexpr int32_t RIBBON_TYPES[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};

    GiftConfigurationComposer(std::vector<int32_t> wrappers, std::vector<int32_t> boxes)
        : Composer(packets::out::GIFT_CONFIGURATION), wrappers_(std::move(wrappers)), boxes_(std::move(boxes)) {}

protected:
    void body(Writer& w) const override {
        w.boolean(true).i32(SPECIAL_PRICE);
        list(w, wrappers_);
        list(w, BOX_TYPES);
        list(w, RIBBON_TYPES);
        list(w, boxes_);
    }

private:
    static void list(Writer& w, std::span<const int32_t> v) {
        w.i32(int32_t(v.size()));
        for (int32_t x : v) w.i32(x);
    }
    std::vector<int32_t> wrappers_, boxes_;
};

}  // namespace hotel
