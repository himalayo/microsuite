// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/inventory/inventory.proto: change the .proto, not this.

#include "hotel/inventory/inventory.api.hpp"

namespace hotel::api::inventory {

void to_pb(const Done& m, hotel_inventory_Done& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Done from_pb(const hotel_inventory_Done& p) {
    (void)p;
    Done m;
    return m;
}

void to_pb(const Nothing& m, hotel_inventory_Nothing& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Nothing from_pb(const hotel_inventory_Nothing& p) {
    (void)p;
    Nothing m;
    return m;
}

void to_pb(const EmptyItems& m, hotel_inventory_EmptyItems& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

EmptyItems from_pb(const hotel_inventory_EmptyItems& p) {
    EmptyItems m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const ShowItems& m, hotel_inventory_ShowItems& p, Arena& arena) {
    (void)arena;
    p.to_user = m.to_user;
    p.of_user = m.of_user;
}

ShowItems from_pb(const hotel_inventory_ShowItems& p) {
    ShowItems m;
    m.to_user = p.to_user;
    m.of_user = p.of_user;
    return m;
}

void to_pb(const Refresh& m, hotel_inventory_Refresh& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

Refresh from_pb(const hotel_inventory_Refresh& p) {
    Refresh m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const NotifyNew& m, hotel_inventory_NotifyNew& p, Arena& arena) {
    p.user_id = m.user_id;
    p.item_ids_count = pb_size_t(m.item_ids.size());
    p.item_ids = arena.array<int32_t>(m.item_ids.size());
    for (size_t i = 0; i < m.item_ids.size(); i++)
        p.item_ids[i] = m.item_ids[i];
}

NotifyNew from_pb(const hotel_inventory_NotifyNew& p) {
    NotifyNew m;
    m.user_id = p.user_id;
    m.item_ids.reserve(p.item_ids_count);
    for (pb_size_t i = 0; i < p.item_ids_count; i++) m.item_ids.push_back(p.item_ids[i]);
    return m;
}

void to_pb(const GiveBadge& m, hotel_inventory_GiveBadge& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.code = pb::str(m.code);
}

GiveBadge from_pb(const hotel_inventory_GiveBadge& p) {
    GiveBadge m;
    m.user_id = p.user_id;
    m.code = pb::str(p.code);
    return m;
}

void to_pb(const Given& m, hotel_inventory_Given& p, Arena& arena) {
    (void)arena;
    p.given = m.given;
}

Given from_pb(const hotel_inventory_Given& p) {
    Given m;
    m.given = p.given;
    return m;
}

bool Api::empty_items(const EmptyItems& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_inventory_tag;
    r.module.inventory.which_call = hotel_inventory_Request_empty_items_tag;
    to_pb(request, r.module.inventory.call.empty_items, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::show_items(const ShowItems& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_inventory_tag;
    r.module.inventory.which_call = hotel_inventory_Request_show_items_tag;
    to_pb(request, r.module.inventory.call.show_items, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::refresh(const Refresh& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_inventory_tag;
    r.module.inventory.which_call = hotel_inventory_Request_refresh_tag;
    to_pb(request, r.module.inventory.call.refresh, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::notify_new(const NotifyNew& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_inventory_tag;
    r.module.inventory.which_call = hotel_inventory_Request_notify_new_tag;
    to_pb(request, r.module.inventory.call.notify_new, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::give_badge(const GiveBadge& request, Then<Given> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_inventory_tag;
    r.module.inventory.which_call = hotel_inventory_Request_give_badge_tag;
    to_pb(request, r.module.inventory.call.give_badge, arena);
    return pb::call<Given>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Given> {
        if (a.which_module != hotel_api_Answer_inventory_tag || a.module.inventory.which_result != hotel_inventory_Answer_given_tag)
            return std::nullopt;
        return from_pb(a.module.inventory.result.given);
    });
}

void Api::dispatch(const hotel_inventory_Event& event) const {
    (void)event;  // it sends none yet
}

}  // namespace hotel::api::inventory

namespace hotel::inventory_api {

namespace {

void put_given(const ::hotel::api::inventory::Given& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_inventory_tag;
    a.module.inventory.which_result = hotel_inventory_Answer_given_tag;
    to_pb(value, a.module.inventory.result.given, arena);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_inventory_Request& request) {
    switch (request.which_call) {
        case hotel_inventory_Request_empty_items_tag:
            return empty_items(h, ::hotel::api::inventory::from_pb(request.call.empty_items), api::Answer<::hotel::api::inventory::Done>(reply, nullptr));
        case hotel_inventory_Request_show_items_tag:
            return show_items(h, ::hotel::api::inventory::from_pb(request.call.show_items), api::Answer<::hotel::api::inventory::Done>(reply, nullptr));
        case hotel_inventory_Request_refresh_tag:
            return refresh(h, ::hotel::api::inventory::from_pb(request.call.refresh), api::Answer<::hotel::api::inventory::Done>(reply, nullptr));
        case hotel_inventory_Request_notify_new_tag:
            return notify_new(h, ::hotel::api::inventory::from_pb(request.call.notify_new), api::Answer<::hotel::api::inventory::Done>(reply, nullptr));
        case hotel_inventory_Request_give_badge_tag:
            return give_badge(h, ::hotel::api::inventory::from_pb(request.call.give_badge), api::Answer<::hotel::api::inventory::Given>(reply, put_given));
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::inventory_api
