// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/wallet/wallet.proto: change the .proto, not this.

// The wallet module's API (hotel/wallet): what a user has to spend, as hAPI's Wallet service. A currency is "credits", or an
// activity point type by number: "0" duckets (Arcturus's pixels), "5" diamonds, or a seasonal one.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/api/typed.hpp"
#include "hotel/wallet/wallet.pb.h"

namespace hotel::api::wallet {

struct Done {};

struct Nothing {};

// What the user has of the currency.
struct Balance {
    int32_t user_id = 0;
    std::string currency = {};
};

struct Amount {
    int32_t amount = 0;
};

// amount added (or taken, when negative), online or not, as Arcturus's giveCredits, givePixels and givePoints; a user online is
// sent the new balance. Answers it. BAD_REQUEST for an amount of 0 or a currency that is none of these.
struct Credit {
    int32_t user_id = 0;
    std::string currency = {};
    int32_t amount = 0;
};

// Each struct to its nanopb form (pointing at it, and at what arena holds: both outlive the encoding), and back.
void to_pb(const Done& m, hotel_wallet_Done& p, Arena& arena);
Done from_pb(const hotel_wallet_Done& p);
void to_pb(const Nothing& m, hotel_wallet_Nothing& p, Arena& arena);
Nothing from_pb(const hotel_wallet_Nothing& p);
void to_pb(const Balance& m, hotel_wallet_Balance& p, Arena& arena);
Balance from_pb(const hotel_wallet_Balance& p);
void to_pb(const Amount& m, hotel_wallet_Amount& p, Arena& arena);
Amount from_pb(const hotel_wallet_Amount& p);
void to_pb(const Credit& m, hotel_wallet_Credit& p, Arena& arena);
Credit from_pb(const hotel_wallet_Credit& p);

// The wallet module's calls, each with what it answers (Done: its status alone). Every call of Request, under its name: the typed
// API (hotel/wallet/wallet.api.hpp, hotel/api/client.hpp) is written from it by scripts/gen_protos.sh.
class Api {
public:
    static constexpr uint32_t MODULE = hotel_api_Request_wallet_tag;  // Grants::module<Api>()

    explicit Api(Local& local) : local_(local) {}

    // Each call: false when the hotel would not take it (its queue is full, or the client is disconnected), and then is
    // not called. then gets the answer on the client's thread; none, and the answer is not waited for.

    // What the user has of the currency.
    bool balance(const Balance& request, Then<Amount> then = {}) const;
    // amount added (or taken, when negative), online or not, as Arcturus's giveCredits, givePixels and givePoints; a user online is
    // sent the new balance. Answers it. BAD_REQUEST for an amount of 0 or a currency that is none of these.
    bool credit(const Credit& request, Then<Amount> then = {}) const;

    // From now on, this module's events (those sent to every client that subscribed; some come unasked).
    bool subscribe() const { return local_.subscribe({hotel_api_Event_wallet_tag}); }

    // An event of this module, to its handler (Client calls it).
    void dispatch(const hotel_wallet_Event& event) const;

private:
    Local& local_;
};

}  // namespace hotel::api::wallet

namespace hotel::api {

template <>
struct CallOf<wallet::Balance> {
    static constexpr uint32_t module = hotel_api_Request_wallet_tag;
    static constexpr uint32_t call = hotel_wallet_Request_balance_tag;
};
template <>
struct CallOf<wallet::Credit> {
    static constexpr uint32_t module = hotel_api_Request_wallet_tag;
    static constexpr uint32_t call = hotel_wallet_Request_credit_tag;
};

}  // namespace hotel::api

namespace hotel {
struct Hotel;
}

namespace hotel::wallet_api {

// What the hotel serves (hotel/wallet/api.cpp defines each), on the game thread: the request, and where its
// answer goes (once, now or later).
void balance(Hotel& h, const ::hotel::api::wallet::Balance& request, api::Answer<::hotel::api::wallet::Amount> answer);
void credit(Hotel& h, const ::hotel::api::wallet::Credit& request, api::Answer<::hotel::api::wallet::Amount> answer);

// A request to the module, to its handler (hotel/api/api.cpp calls it): BAD_REQUEST for a call it does not know.
void serve(Hotel& h, const api::Reply& reply, const hotel_wallet_Request& request);

}  // namespace hotel::wallet_api
