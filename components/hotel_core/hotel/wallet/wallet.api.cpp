// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/wallet/wallet.proto: change the .proto, not this.

#include "hotel/wallet/wallet.api.hpp"

namespace hotel::api::wallet {

void to_pb(const Done& m, hotel_wallet_Done& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Done from_pb(const hotel_wallet_Done& p) {
    (void)p;
    Done m;
    return m;
}

void to_pb(const Nothing& m, hotel_wallet_Nothing& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Nothing from_pb(const hotel_wallet_Nothing& p) {
    (void)p;
    Nothing m;
    return m;
}

void to_pb(const Balance& m, hotel_wallet_Balance& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.currency = pb::str(m.currency);
}

Balance from_pb(const hotel_wallet_Balance& p) {
    Balance m;
    m.user_id = p.user_id;
    m.currency = pb::str(p.currency);
    return m;
}

void to_pb(const Amount& m, hotel_wallet_Amount& p, Arena& arena) {
    (void)arena;
    p.amount = m.amount;
}

Amount from_pb(const hotel_wallet_Amount& p) {
    Amount m;
    m.amount = p.amount;
    return m;
}

void to_pb(const Credit& m, hotel_wallet_Credit& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.currency = pb::str(m.currency);
    p.amount = m.amount;
}

Credit from_pb(const hotel_wallet_Credit& p) {
    Credit m;
    m.user_id = p.user_id;
    m.currency = pb::str(p.currency);
    m.amount = p.amount;
    return m;
}

bool Api::balance(const Balance& request, Then<Amount> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_wallet_tag;
    r.module.wallet.which_call = hotel_wallet_Request_balance_tag;
    to_pb(request, r.module.wallet.call.balance, arena);
    return pb::call<Amount>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Amount> {
        if (a.which_module != hotel_api_Answer_wallet_tag || a.module.wallet.which_result != hotel_wallet_Answer_amount_tag)
            return std::nullopt;
        return from_pb(a.module.wallet.result.amount);
    });
}

bool Api::credit(const Credit& request, Then<Amount> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_wallet_tag;
    r.module.wallet.which_call = hotel_wallet_Request_credit_tag;
    to_pb(request, r.module.wallet.call.credit, arena);
    return pb::call<Amount>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Amount> {
        if (a.which_module != hotel_api_Answer_wallet_tag || a.module.wallet.which_result != hotel_wallet_Answer_amount_tag)
            return std::nullopt;
        return from_pb(a.module.wallet.result.amount);
    });
}

void Api::dispatch(const hotel_wallet_Event& event) const {
    (void)event;  // it sends none yet
}

}  // namespace hotel::api::wallet

namespace hotel::wallet_api {

namespace {

void put_amount(const ::hotel::api::wallet::Amount& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_wallet_tag;
    a.module.wallet.which_result = hotel_wallet_Answer_amount_tag;
    to_pb(value, a.module.wallet.result.amount, arena);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_wallet_Request& request) {
    switch (request.which_call) {
        case hotel_wallet_Request_balance_tag:
            return balance(h, ::hotel::api::wallet::from_pb(request.call.balance), api::Answer<::hotel::api::wallet::Amount>(reply, put_amount));
        case hotel_wallet_Request_credit_tag:
            return credit(h, ::hotel::api::wallet::from_pb(request.call.credit), api::Answer<::hotel::api::wallet::Amount>(reply, put_amount));
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::wallet_api
