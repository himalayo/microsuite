#include "hotel/trading/trading.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cJSON.h"

#include "core/clock.hpp"
#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/inventory/record.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

constexpr int64_t TRADE_COOLDOWN_S = 10;
constexpr std::string_view TRADING = "trd";  // RoomUnitStatus.TRADING

// TradeStartFailComposer's codes.
enum class OpenFailed : int32_t { YouTradingOff = 2, TargetTradingNotAllowed = 4, RoomNotAllowed = 6, YouAlreadyTrading = 7, TargetAlreadyTrading = 8 };
// TradeClosedComposer's.
enum class Closed : int32_t { UserCancelled = 0, ItemsNotFound = 1 };

int64_t now_s() { return core::now_us() / core::US_PER_S; }

// ---- composers ----

class TradeOpenedComposer : public Composer {
public:
    explicit TradeOpenedComposer(const Trade& t) : Composer(packets::out::TRADE_OPENED), t_(t) {}
protected:
    void body(Writer& w) const override {
        for (const TradeSide& s : t_.sides) w.i32(s.user_id).i32(1);
    }
private:
    const Trade& t_;
};

class TradeOpenFailedComposer : public Composer {
public:
    TradeOpenFailedComposer(OpenFailed code, std::string_view username)
        : Composer(packets::out::TRADE_OPEN_FAILED), code_(code), username_(username) {}
protected:
    void body(Writer& w) const override { w.i32(int32_t(code_)).str(username_); }
private:
    OpenFailed code_;
    std::string_view username_;
};

// Arcturus's getCreditsByItem: CF_<n> and CFC_<n> are worth n credits.
int32_t credits_of(const items::ItemDefinition& d) {
    const std::string& name = d.name();
    if (!name.starts_with("CF_") && !name.starts_with("CFC_")) return 0;
    const size_t from = name.find('_') + 1;
    const size_t to = name.find('_', from);
    const std::string_view n = std::string_view{name}.substr(from, to == std::string::npos ? std::string::npos : to - from);
    int64_t worth = 0;
    if (n.empty() || n.size() > 10) return 0;
    for (size_t i = (n[0] == '-' || n[0] == '+') && n.size() > 1 ? 1 : 0; i < n.size(); i++) {
        if (n[i] < '0' || n[i] > '9') return 0;
        worth = worth * 10 + (n[i] - '0');
    }
    if (n[0] == '-') worth = -worth;
    return worth < INT32_MIN || worth > INT32_MAX ? 0 : int32_t(worth);
}

// Arcturus's TradeUpdateComposer: each side's items as the inventory shows them, how many, and what they are worth in credits.
class TradeItemsComposer : public Composer {
public:
    explicit TradeItemsComposer(const Trade& t) : Composer(packets::out::TRADE_ITEMS), t_(t) {}
protected:
    void body(Writer& w) const override {
        for (const TradeSide& s : t_.sides) {
            w.i32(s.user_id).i32(int32_t(s.items.size()));
            int32_t credits = 0;
            for (const TradedItem& t : s.items) {
                const inventory::Item& item = t.item;
                const items::ItemDefinition& d = *t.definition;
                const char type = char(d.type());
                w.i32(item.id).str(std::string_view(&type, 1)).i32(item.id).i32(d.sprite_id()).i32(0);
                w.boolean(d.allow_inventory_stack() && !item.limited());
                write_item_data(w, item, d);
                w.i32(0).i32(0).i32(0);
                if (d.type() == items::FurnitureType::Floor) w.i32(0);
                credits += credits_of(d);
            }
            w.i32(int32_t(s.items.size())).i32(credits);
        }
    }
private:
    const Trade& t_;
};

class TradeAcceptedComposer : public Composer {
public:
    explicit TradeAcceptedComposer(const TradeSide& s) : Composer(packets::out::TRADE_ACCEPTED), id_(s.user_id), accepted_(s.accepted) {}
protected:
    void body(Writer& w) const override { w.i32(id_).i32(accepted_ ? 1 : 0); }
private:
    int32_t id_;
    bool accepted_;
};

class TradeClosedComposer : public Composer {
public:
    TradeClosedComposer(int32_t user_id, Closed why) : Composer(packets::out::TRADE_CLOSED), id_(user_id), why_(why) {}
protected:
    void body(Writer& w) const override { w.i32(id_).i32(int32_t(why_)); }
private:
    int32_t id_;
    Closed why_;
};

// ---- trades ----

Trade* trade_of(Hotel& h, int32_t user_id) {
    for (Trade& t : h.trades)
        for (const TradeSide& s : t.sides)
            if (s.user_id == user_id) return &t;
    return nullptr;
}

TradeSide& side_of(Trade& t, int32_t user_id) { return t.sides[0].user_id == user_id ? t.sides[0] : t.sides[1]; }

void send_both(Hotel& h, const Trade& t, const Composer& p) {
    for (const TradeSide& s : t.sides)
        if (User* u = h.users.find_by_id(s.user_id)) send_to(*u, p);
}

RoomUnit* unit_of(Hotel& h, int32_t user_id) {
    User* u = h.users.find_by_id(user_id);
    return u && u->room ? u->room->unit_of(*u) : nullptr;
}

void show_status(Room& room, RoomUnit& unit) {
    send_room(room, RoomUserStatusComposer{std::span<const RoomUnit>{&unit, 1}});
    status_sent(unit);
}

// Arcturus's removeStatusses: the status off each, the room shown it.
void remove_statuses(Hotel& h, const Trade& t) {
    for (const TradeSide& s : t.sides) {
        RoomUnit* unit = unit_of(h, s.user_id);
        if (!unit) continue;
        std::erase_if(unit->statuses, [](const auto& st) { return st.first == TRADING; });
        show_status(*h.users.find_by_id(s.user_id)->room, *unit);
    }
}

// What either side offers changed: both accept it again, and confirm it again. Arcturus clears only the accepting, so a confirm
// made before the change still counted after it: one side could confirm, the other take back what it offered, put in something
// else, accept and confirm, and the trade went through on the first side's word about what was no longer there.
void clear_accepted(Trade& t) {
    for (TradeSide& s : t.sides) s.accepted = s.confirmed = false;
}

// The side's items to its user, past their inventory's limit if need be: they were theirs, and counted in it when offered.
void items_back(Hotel& h, TradeSide& s) {
    if (User* u = h.users.find_by_id(s.user_id))
        for (TradedItem& t : s.items) u->inventory.items.receive(std::move(t.item), true);
    s.items.clear();
}

void forget(Hotel& h, const Trade& t) {
    std::erase_if(h.trades, [&t](const Trade& x) { return &x == &t; });
}

// Arcturus's stopTrade: the items back, both told who ended it.
void stop(Hotel& h, Trade& t, int32_t by) {
    remove_statuses(h, t);
    clear_accepted(t);
    for (TradeSide& s : t.sides) items_back(h, s);
    send_both(h, t, TradeItemsComposer{t});
    send_both(h, t, TradeClosedComposer{by, Closed::UserCancelled});
    forget(h, t);
}

// Arcturus's tradeItems: each side's items to the other, credit furniture as credits. False, and nothing moved, when an item
// offered is back in its owner's inventory (Arcturus's check), or the other's inventory has no room for what they would get:
// Arcturus gives it anyway, and the inventory, full, would lose it.
bool swap_items(Hotel& h, Trade& t) {
    User* users[2] = {h.users.find_by_id(t.sides[0].user_id), h.users.find_by_id(t.sides[1].user_id)};
    const auto refuse = [&](int32_t user_id) {
        const RoomUnit* unit = unit_of(h, user_id);
        send_both(h, t, TradeClosedComposer{unit ? unit->id : 0, Closed::ItemsNotFound});
        return false;
    };
    for (size_t i = 0; i < 2; i++) {
        if (!users[i]) return refuse(t.sides[i].user_id);
        for (const TradedItem& item : t.sides[i].items)
            if (users[i]->inventory.items.find(item.item.id)) return refuse(t.sides[i].user_id);
    }
    for (size_t to = 0; to < 2; to++) {
        const auto incoming = std::ranges::count_if(t.sides[1 - to].items, [](const TradedItem& i) { return credits_of(*i.definition) <= 0; });
        if (users[to]->inventory.items.size() + size_t(incoming) > core::MAX_INVENTORY_ITEMS) return refuse(t.sides[to].user_id);
    }
    std::vector<int32_t> received[2];
    int64_t credits[2] = {0, 0};
    for (size_t from = 0; from < 2; from++) {
        const size_t to = 1 - from;
        for (TradedItem& item : t.sides[from].items) {
            if (const int32_t worth = credits_of(*item.definition); worth > 0) {
                credits[to] += worth;
                continue;
            }
            received[to].push_back(item.item.id);
            // Room was made for it above; should it still not fit, it stays its owner's rather than being lost.
            if (!users[to]->inventory.items.receive(item.item)) users[from]->inventory.items.receive(std::move(item.item), true);
        }
        t.sides[from].items.clear();
    }
    for (size_t i = 0; i < 2; i++)
        if (credits[i] != 0) {
            users[i]->add_credits(credits[i]);
            send_to(*users[i], UserCreditsComposer{*users[i]});
        }
    for (size_t i = 0; i < 2; i++) send_to(*users[i], AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, received[i]});
    for (size_t i = 0; i < 2; i++) send_to(*users[i], InventoryRefreshComposer{});
    return true;
}

// Arcturus's accept: both told; once both have, both are asked to confirm. Taking it back takes back both confirmations: they were
// for what both had accepted.
void accept(Hotel& h, Trade& t, TradeSide& s, bool value) {
    s.accepted = value;
    if (!value)
        for (TradeSide& side : t.sides) side.confirmed = false;
    send_both(h, t, TradeAcceptedComposer{s});
    if (std::ranges::all_of(t.sides, &TradeSide::accepted)) send_both(h, t, Composer{packets::out::TRADE_CONFIRMATION});
}

// The items of the user's inventory with those ids, once their definitions are there, into their side of the trade: those that
// may be traded, each once. Offering one (Arcturus's offerItem) that cannot be offered does nothing; offering many
// (offerMultipleItems) shows the trade again whatever was offered.
void offer(Hotel& h, User& u, std::vector<int32_t> item_ids, bool many) {
    std::vector<int32_t> definitions;
    for (const int32_t id : item_ids)
        if (const inventory::Item* item = u.inventory.items.find(id)) definitions.push_back(item->definition_id);
    if (definitions.empty() && !many) return;
    h.item_definitions.fetch(std::move(definitions), [&h, user_id = u.id, item_ids = std::move(item_ids), many](
                                                         bool, std::vector<items::Definition>& defs) {
        User* u = h.users.find_by_id(user_id);
        Trade* t = u ? trade_of(h, user_id) : nullptr;
        if (!t) return;
        TradeSide& s = side_of(*t, user_id);
        bool any = false;
        for (const int32_t id : item_ids) {
            const inventory::Item* item = u->inventory.items.find(id);
            if (!item) continue;
            const auto def = std::ranges::find_if(defs, [item](const items::Definition& d) { return d && d->id() == item->definition_id; });
            if (def == defs.end() || !(*def)->allow_trade()) continue;
            s.items.push_back({*item, *def});
            u->inventory.items.remove(id);
            any = true;
        }
        if (!any && !many) return;
        clear_accepted(*t);
        send_both(h, *t, TradeItemsComposer{*t});
    });
}

// ---- events ----

void start_cooldown(Hotel&, const UserLoggedIn& e) { e.user.last_trade_s = now_s(); }

// What the user offers in an open trade is out of their inventory, but still theirs: saved among their items (the inventory's record,
// written before this), so that a hotel stopped before the trade ends has them back in the inventory when they are loaded. The
// record is what the user owns, whatever their trades: read and written again, it is the same.
void save_offered(Hotel& h, const UserSaving& e) {
    Trade* t = trade_of(h, e.user.id);
    if (!t) return;
    cJSON* items = cJSON_GetObjectItemCaseSensitive(e.record, "items");
    if (!cJSON_IsArray(items)) items = cJSON_AddArrayToObject(e.record, "items");
    for (const TradedItem& i : side_of(*t, e.user.id).items) {
        cJSON* x = cJSON_CreateObject();
        inventory::write_item(x, i.item);
        cJSON_AddItemToArray(items, x);
    }
}

void left_room(Hotel& h, const VisitorLeft& e) {
    if (Trade* t = trade_of(h, e.visitor.id)) stop(h, *t, e.visitor.id);
}

}  // namespace

// Arcturus's TradeStartEvent.
bool on_trade_open(Hotel& h, Connection& c, Reader& r) {
    User& u = *c.user;
    const int64_t now = now_s();
    if (now - u.last_trade_s <= TRADE_COOLDOWN_S) return true;
    u.last_trade_s = now;
    const int32_t unit_id = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me || unit_id < 0 || unit_id == me->id) return true;
    const bool anywhere = u.rank().trade_anywhere == Access::Yes;
    if ((room->trade_mode == 0 || (room->trade_mode == 1 && u.id != room->owner_id)) && !anywhere)
        return send(c, TradeOpenFailedComposer{OpenFailed::RoomNotAllowed, ""}), true;
    RoomUnit* other = room->unit_by_id(unit_id);
    if (!other || !other->is_user()) return true;
    User& target = *other->user;
    if (target.ignores(u)) return true;
    // By the trades open, not by the units' trading status, as Arcturus: whatever takes the status off a unit would let it open a
    // second trade, with its items in the first.
    if (trade_of(h, u.id)) return send(c, TradeOpenFailedComposer{OpenFailed::YouAlreadyTrading, ""}), true;
    if (!u.can_trade) return send(c, TradeOpenFailedComposer{OpenFailed::YouTradingOff, ""}), true;
    if (trade_of(h, target.id)) return send(c, TradeOpenFailedComposer{OpenFailed::TargetAlreadyTrading, target.username()}), true;
    if (!target.can_trade) return send(c, TradeOpenFailedComposer{OpenFailed::TargetTradingNotAllowed, target.username()}), true;
    Trade& t = h.trades.emplace_back();
    t.room_id = room->id;
    t.sides[0].user_id = u.id;
    t.sides[1].user_id = target.id;
    // Arcturus's initializeTradeStatus: each trading, the room shown it unless they are walking.
    for (RoomUnit* unit : {me, other}) {
        unit->statuses.emplace_back(TRADING, "");
        if (unit->x == unit->goal_x && unit->y == unit->goal_y) show_status(*room, *unit);
    }
    send_both(h, t, TradeOpenedComposer{t});
    return true;
}

bool on_trade_offer(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    if (c.user->room && trade_of(h, c.user->id)) offer(h, *c.user, {id}, false);
    return true;
}

bool on_trade_offer_many(Hotel& h, Connection& c, Reader& r) {
    const int32_t n = r.i32();
    if (!r.ok() || n < 0 || n > int32_t(core::MAX_INVENTORY_ITEMS)) return r.ok();
    std::vector<int32_t> ids;
    for (int32_t i = 0; i < n; i++) ids.push_back(r.i32());
    if (!r.ok()) return false;
    if (!c.user->room || !trade_of(h, c.user->id)) return true;
    offer(h, *c.user, std::move(ids), true);
    return true;
}

bool on_trade_take_back(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    Trade* t = trade_of(h, c.user->id);
    if (!t) return true;
    TradeSide& s = side_of(*t, c.user->id);
    const auto it = std::ranges::find(s.items, id, [](const TradedItem& x) { return x.item.id; });
    if (s.accepted || it == s.items.end()) return true;
    c.user->inventory.items.receive(std::move(it->item), true);
    s.items.erase(it);
    clear_accepted(*t);
    send_both(h, *t, TradeItemsComposer{*t});
    return true;
}

bool on_trade_accept(Hotel& h, Connection& c, Reader&) {
    if (Trade* t = trade_of(h, c.user->id)) accept(h, *t, side_of(*t, c.user->id), true);
    return true;
}

bool on_trade_unaccept(Hotel& h, Connection& c, Reader&) {
    if (Trade* t = trade_of(h, c.user->id)) accept(h, *t, side_of(*t, c.user->id), false);
    return true;
}

// Arcturus's confirm: both told; once both have, the items change hands and the window closes.
bool on_trade_confirm(Hotel& h, Connection& c, Reader&) {
    Trade* t = trade_of(h, c.user->id);
    if (!t) return true;
    TradeSide& s = side_of(*t, c.user->id);
    // Only what both have accepted is confirmed (Arcturus asks only that this side has).
    if (!std::ranges::all_of(t->sides, &TradeSide::accepted)) return true;
    s.confirmed = true;
    send_both(h, *t, TradeAcceptedComposer{s});
    if (!std::ranges::all_of(t->sides, &TradeSide::confirmed)) return true;
    remove_statuses(h, *t);  // either way it ends (Arcturus leaves the status on both when it fails)
    if (swap_items(h, *t)) {
        send_both(h, *t, Composer{packets::out::TRADE_WINDOW_CLOSE});
        send_both(h, *t, Composer{packets::out::TRADE_DONE});
    }
    for (TradeSide& side : t->sides) items_back(h, side);  // what could not be swapped
    forget(h, *t);
    return true;
}

bool on_trade_stop(Hotel& h, Connection& c, Reader&) {
    if (Trade* t = trade_of(h, c.user->id)) stop(h, *t, c.user->id);
    return true;
}

void listen_trading(Hotel& h) {
    h.events.listen<UserLoggedIn>(start_cooldown);
    h.rooms.events.listen<VisitorLeft>(left_room);
}

void listen_trading_record(Hotel& h) {
    h.events.listen<UserSaving>(save_offered);
}

void route_trading(Router& router) {
    namespace in = packets::in;
    router.add(in::TRADE_OPEN, on_trade_open);
    router.add(in::TRADE_OFFER, on_trade_offer);
    router.add(in::TRADE_OFFER_MANY, on_trade_offer_many);
    router.add(in::TRADE_TAKE_BACK, on_trade_take_back);
    router.add(in::TRADE_ACCEPT, on_trade_accept);
    router.add(in::TRADE_UNACCEPT, on_trade_unaccept);
    router.add(in::TRADE_CONFIRM, on_trade_confirm);
    router.add(in::TRADE_CANCEL, on_trade_stop);
    router.add(in::TRADE_CLOSE, on_trade_stop);
}

}  // namespace hotel
