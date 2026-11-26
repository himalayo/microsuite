#include "hotel/catalog/club_gifts.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/catalog/catalog.hpp"
#include "hotel/catalog/composers.hpp"
#include "hotel/common/java.hpp"
#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/items/definitions.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "club_gifts";

using core::resp::Reply;
using items::Definition;

constexpr int64_t DAY_S = 86400;

int64_t now_s() { return core::now_us() / core::US_PER_S; }

// The club days an offer needs: its extradata as Integer.parseInt reads it, 0 when it does not parse.
int32_t days_required(const catalog::Offer& o) {
    int32_t days = 0;
    return java::parse_int(o.extradata, days) ? days : 0;
}

std::vector<catalog::Offer> offers_of(const Reply& chunks) {
    std::vector<catalog::Offer> offers;
    catalog::for_each_line(chunks, [&](std::string_view line) {
        if (std::optional<catalog::Offer> o = catalog::Offer::parse(line)) offers.push_back(std::move(*o));
    });
    return offers;
}

// [int32 days until the next gift][int32 gifts left][int32 n][n x the offer, as on a page]
// [int32 n]([int32 offer id][bool club only][int32 days required][bool the user has had them]): Arcturus's ClubGiftsComposer.
// The offers' limited editions are sent as none sold: club gifts are not limited editions.
class ClubGiftInfoComposer : public Composer {
public:
    ClubGiftInfoComposer(int32_t days_to_next, int32_t gifts_left, int32_t days_as_club, std::vector<catalog::Offer> offers)
        : Composer(packets::out::CLUB_GIFT_INFO), days_to_next_(days_to_next), gifts_left_(gifts_left),
          days_as_club_(days_as_club), offers_(std::move(offers)) {}

protected:
    void body(Writer& w) const override {
        w.i32(days_to_next_).i32(gifts_left_);
        w.i32(int32_t(offers_.size()));
        for (const catalog::Offer& o : offers_) catalog::write_offer(w, o, 0);
        w.i32(int32_t(offers_.size()));
        for (const catalog::Offer& o : offers_) {
            const int32_t days = days_required(o);
            w.i32(o.id).boolean(o.club_only).i32(days).boolean(days <= days_as_club_);
        }
    }

private:
    int32_t days_to_next_, gifts_left_, days_as_club_;
    std::vector<catalog::Offer> offers_;
};

// [str the name chosen][int32 n][n x the furniture given, as Arcturus's Item.serialize]: ClubGiftReceivedComposer.
class ClubGiftReceivedComposer : public Composer {
public:
    ClubGiftReceivedComposer(std::string name, std::vector<Definition> given)
        : Composer(packets::out::CLUB_GIFT_RECEIVED), name_(std::move(name)), given_(std::move(given)) {}

protected:
    void body(Writer& w) const override {
        w.str(name_).i32(int32_t(given_.size()));
        for (const Definition& d : given_) {
            const char type[2] = {text::lower(char(d->type())), 0};
            w.str(type);
            if (d->type() == items::FurnitureType::Badge) {
                w.str(d->custom_params());
                continue;
            }
            w.i32(d->sprite_id()).str(param(*d)).i32(1).boolean(false);  // product count, not limited
        }
    }

private:
    static std::string_view param(const items::ItemDefinition& d) {
        const std::string_view name = d.name();
        if (name.find("wallpaper_single") != name.npos || name.find("floor_single") != name.npos ||
            name.find("landscape_single") != name.npos) {
            const std::vector<std::string_view> parts = catalog::java_split(name, "_");
            return parts.size() > 2 ? parts[2] : std::string_view{};  // where Arcturus's [2] would throw
        }
        if (d.type() == items::FurnitureType::Robot || text::iequals(name, "poster") || name.starts_with("SONG "))
            return d.custom_params();
        return {};
    }

    std::string name_;
    std::vector<Definition> given_;
};

// [int32 gifts left]: PickMonthlyClubGiftNotificationComposer.
class ClubGiftNotificationComposer : public Composer {
public:
    explicit ClubGiftNotificationComposer(int32_t count) : Composer(packets::out::CLUB_GIFT_NOTIFICATION), count_(count) {}

protected:
    void body(Writer& w) const override { w.i32(count_); }

private:
    int32_t count_;
};

void fail(User& u) {
    if (Connection* c = connection_of(u)) send(*c, AlertPurchaseFailedComposer{AlertPurchaseFailedComposer::SERVER_ERROR});
}

std::vector<core::redis::Command> offers_query() {
    return {{"LRANGE", catalog::CLUB_GIFTS_KEY, "0", std::to_string(catalog::max_chunks() - 1)}};
}

void send_info(User& u, std::vector<catalog::Offer> offers) {
    Connection* c = connection_of(u);
    if (!c) return;
    const int64_t now = now_s();
    const inventory::ClubComponent& club = u.inventory.club;
    send(*c, ClubGiftInfoComposer{int32_t(club.until_next_month_s(now) / DAY_S), club.gifts_left(now),
                                  int32_t(club.past_s(now) / DAY_S), std::move(offers)});
}

// Once the definitions are there: the gift is given, unless another was chosen meanwhile.
void give(Hotel& h, UserRef ref, const std::string& name, bool ok, const std::vector<Definition>& definitions) {
    User* u = h.users.find(ref);
    if (!u) return;
    if (!ok) {
        LOGW(TAG, "Redis unavailable: user %ld's club gift %s not given", long(u->id), name.c_str());
        return fail(*u);
    }
    if (u->inventory.club.gifts_left(now_s()) < 1) return fail(*u);
    std::vector<Definition> given;
    std::vector<int32_t> ids;
    for (const Definition& d : definitions) {
        if (!d) continue;
        const inventory::Item* item = u->inventory.items.add(d->id());
        if (!item) continue;  // the inventory is full
        given.push_back(d);
        ids.push_back(item->id);
    }
    u->inventory.club.claim_gift();
    Connection* c = connection_of(*u);
    if (!c) return;
    for (const int32_t id : ids) send(*c, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, id});  // one each, as createGift
    send(*c, ClubGiftReceivedComposer{name, std::move(given)});
}

void choose(Hotel& h, User& u, const std::string& name, const core::redis::Result& res) {
    if (!res.ok) {
        LOGW(TAG, "Redis unavailable: user %ld's club gift %s not given", long(u.id), name.c_str());
        return fail(u);
    }
    const std::vector<catalog::Offer> offers = offers_of(res.replies[0]);
    const auto o = std::ranges::find_if(offers, [&](const catalog::Offer& x) { return text::iequals(x.name, name); });
    if (o == offers.end()) return fail(u);
    if (days_required(*o) > u.inventory.club.past_s(now_s()) / DAY_S) return fail(u);
    std::vector<int32_t> ids;  // one of each furniture: getBaseItems
    for (const catalog::Product& p : o->products)
        if (std::ranges::find(ids, p.definition_id) == ids.end()) ids.push_back(p.definition_id);
    const UserRef ref = u.ref();
    const bool queued = h.item_definitions.fetch(std::move(ids), [&h, ref, name](bool ok, std::vector<Definition>& definitions) {
        give(h, ref, name, ok, definitions);
    });
    if (!queued) {
        LOGW(TAG, "Redis queue full: user %ld's club gift %s not given", long(u.id), name.c_str());
        fail(u);
    }
}

void notify(User& u) {
    const int32_t left = u.inventory.club.gifts_left(now_s());
    if (Connection* c = connection_of(u); c && left > 0) send(*c, ClubGiftNotificationComposer{left});
}

void on_logged_in(Hotel&, const UserLoggedIn& e) { notify(e.user); }
void on_club_joined(Hotel&, const ClubJoined& e) { notify(e.user); }

}  // namespace

bool on_club_gift_info(Hotel& h, Connection& c, Reader&) {
    const bool queued = query_for(h, *c.user, offers_query(), [](Hotel&, User& u, core::redis::Result& res) {
        if (!res.ok) LOGW(TAG, "Redis unavailable: no club gifts shown to user %ld", long(u.id));
        send_info(u, res.ok ? offers_of(res.replies[0]) : std::vector<catalog::Offer>{});
    });
    if (!queued) {
        LOGW(TAG, "Redis queue full: no club gifts shown to user %ld", long(c.user->id));
        send_info(*c.user, {});
    }
    return true;
}

bool on_select_club_gift(Hotel& h, Connection& c, Reader& r) {
    std::string name(r.str());
    if (!r.ok()) return false;
    User& u = *c.user;
    if (name.empty() || u.inventory.club.gifts_left(now_s()) < 1) {
        fail(u);
        return true;
    }
    const bool queued = query_for(h, u, offers_query(), [name](Hotel& h, User& u, core::redis::Result& res) { choose(h, u, name, res); });
    if (!queued) {
        LOGW(TAG, "Redis queue full: user %ld's club gift %s not given", long(u.id), name.c_str());
        fail(u);
    }
    return true;
}

void listen_club_gifts(Events& events) {
    events.listen<UserLoggedIn>(on_logged_in);
    events.listen<ClubJoined>(on_club_joined);
}

}  // namespace hotel
