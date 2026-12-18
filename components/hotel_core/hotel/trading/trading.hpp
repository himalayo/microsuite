// Trading furniture between two users in a room, as Arcturus's RoomTrade does it as Nitro sees it: one opens a trade with another
// (the room's trade mode allowing, and not within ten seconds of logging in or of their last), each offers items from their
// inventory and takes them back, both accept and then confirm, and the items change hands; credit furniture (CF_ and CFC_) is
// cashed in on the way. Leaving the room, cancelling or closing ends a trade, the items going back.
//
// What is offered is out of its owner's inventory while the trade is open, as Arcturus keeps it, but saved with them: a hotel
// stopped then gives it back when they are loaded. Unlike Arcturus, a change to what is offered takes back both sides' accepting
// and confirming, and nothing changes hands into an inventory with no room for it.
#pragma once

#include <array>
#include <cstdint>
#include <list>
#include <vector>

#include "hotel/inventory/items.hpp"
#include "hotel/items/definitions.hpp"

namespace hotel {

struct Hotel;
struct Connection;
class Reader;
class Router;

struct TradedItem {
    inventory::Item item;
    items::Definition definition;
};

struct TradeSide {
    int32_t user_id = 0;
    std::vector<TradedItem> items;  // in the order offered
    bool accepted = false, confirmed = false;
};

struct Trade {
    int32_t room_id = 0;
    std::array<TradeSide, 2> sides;  // who opened it first
};

// The trades open, in the order opened (Arcturus's Room.activeTrades).
using Trades = std::list<Trade>;

// [int32 unit]: a trade with the user of that unit (TradingOpenFailed when the room does not allow it, or either is trading).
bool on_trade_open(Hotel& h, Connection& c, Reader& r);
// [int32 item]: and [int32 n][n x int32 item]: the user offers items from their inventory, which the trade shows both.
bool on_trade_offer(Hotel& h, Connection& c, Reader& r);
bool on_trade_offer_many(Hotel& h, Connection& c, Reader& r);
// [int32 item]: an item offered taken back, before the user accepts.
bool on_trade_take_back(Hotel& h, Connection& c, Reader& r);
bool on_trade_accept(Hotel& h, Connection& c, Reader& r);
bool on_trade_unaccept(Hotel& h, Connection& c, Reader& r);
// Once both accepted: when both have confirmed, the items change hands.
bool on_trade_confirm(Hotel& h, Connection& c, Reader& r);
// Cancelling and closing: the trade ends, the items back where they were.
bool on_trade_stop(Hotel& h, Connection& c, Reader& r);

// A trade ends with its room for who leaves; the trade cooldown starts at login.
void listen_trading(Hotel& h);
// What a user offers in an open trade, saved among their items, so it is in their inventory when they are loaded: after the
// inventory's record.
void listen_trading_record(Hotel& h);
void route_trading(Router& router);

}  // namespace hotel
