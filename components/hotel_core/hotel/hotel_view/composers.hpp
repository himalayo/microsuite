// Outgoing packets of the hotel view: its campaign and countdowns, the next limited offer, the news, the hall of fame and the bonus
// rare.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"

namespace hotel {

// The seconds left until a date the client named (Arcturus's HotelViewSecondsUntilComposer).
class SecondsUntilComposer : public Composer {
public:
    SecondsUntilComposer(std::string_view date, int32_t seconds) : Composer(packets::out::SECONDS_UNTIL), date_(date), seconds_(seconds) {}
protected:
    void body(Writer& w) const override { w.str(date_).i32(seconds_); }
private:
    std::string_view date_;
    int32_t seconds_;
};

// The campaign the hotel view shows: the scheduling string asked about, and its code (Arcturus's HotelViewDataComposer).
class CurrentTimingCodeComposer : public Composer {
public:
    CurrentTimingCodeComposer(std::string_view scheduling, std::string_view code)
        : Composer(packets::out::CURRENT_TIMING_CODE), scheduling_(scheduling), code_(code) {}
protected:
    void body(Writer& w) const override { w.str(scheduling_).str(code_); }
private:
    std::string_view scheduling_, code_;
};

// When the next limited offer appears (-1: it has), and which, as Arcturus's HotelViewNextLTDAvailableComposer sends them: its
// page's id where Nitro reads the offer's, and the other way round.
class LimitedOfferAppearingNextComposer : public Composer {
public:
    LimitedOfferAppearingNextComposer(int32_t seconds, int32_t first, int32_t second, std::string_view item)
        : Composer(packets::out::LIMITED_OFFER_APPEARING_NEXT), seconds_(seconds), first_(first), second_(second), item_(item) {}
protected:
    void body(Writer& w) const override { w.i32(seconds_).i32(first_).i32(second_).str(item_); }
private:
    int32_t seconds_, first_, second_;
    std::string_view item_;
};

// A badge reward button's configuration (Arcturus's HotelViewBadgeButtonConfigComposer): the badge it gives, and whether it is on.
class BadgeButtonComposer : public Composer {
public:
    BadgeButtonComposer(std::string badge, bool enabled) : Composer(packets::out::BADGE_BUTTON), badge_(std::move(badge)), enabled_(enabled) {}
protected:
    void body(Writer& w) const override { w.str(badge_).boolean(enabled_); }
private:
    std::string badge_;
    bool enabled_;
};

// A competition's hall of fame (Arcturus's HallOfFameComposer): its name, and nobody in it, as nobody has hall of fame points here.
class HallOfFameComposer : public Composer {
public:
    explicit HallOfFameComposer(std::string_view goal) : Composer(packets::out::COMMUNITY_GOAL_HALL_OF_FAME), goal_(goal) {}
protected:
    void body(Writer& w) const override { w.str(goal_).i32(0); }
private:
    std::string_view goal_;
};

// One of the hotel view's news (Arcturus's NewsWidget).
struct NewsArticle {
    int32_t id = 0;
    std::string_view title, text, button;
    int32_t button_type = 0;  // 1: a link in the client, 0: a web page
    std::string_view link, image;
};

// The hotel view's news, newest first (Arcturus's NewsListComposer).
class PromoArticlesComposer : public Composer {
public:
    explicit PromoArticlesComposer(std::span<const NewsArticle> news) : Composer(packets::out::PROMO_ARTICLES), news_(news) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(news_.size()));
        for (const NewsArticle& n : news_) w.i32(n.id).str(n.title).str(n.text).str(n.button).i32(n.button_type).str(n.link).str(n.image);
    }
private:
    std::span<const NewsArticle> news_;
};

// The bonus rare the hotel view promotes (Arcturus's BonusRareComposer): the furniture, how many points get it, how many are still
// needed.
class BonusRareInfoComposer : public Composer {
public:
    BonusRareInfoComposer(std::string_view item, int32_t item_id, int32_t points, int32_t still_needed)
        : Composer(packets::out::BONUS_RARE_INFO), item_(item), item_id_(item_id), points_(points), needed_(still_needed) {}
protected:
    void body(Writer& w) const override { w.str(item_).i32(item_id_).i32(points_).i32(needed_); }
private:
    std::string_view item_;
    int32_t item_id_, points_, needed_;
};

}  // namespace hotel
