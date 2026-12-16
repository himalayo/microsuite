// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/bots/bots.proto: change the .proto, not this.

#include "hotel/bots/bots.api.hpp"

namespace hotel::api::bots {

void to_pb(const Done& m, hotel_bots_Done& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Done from_pb(const hotel_bots_Done& p) {
    (void)p;
    Done m;
    return m;
}

void to_pb(const Nothing& m, hotel_bots_Nothing& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Nothing from_pb(const hotel_bots_Nothing& p) {
    (void)p;
    Nothing m;
    return m;
}

void to_pb(const GetRoomBots& m, hotel_bots_GetRoomBots& p, Arena& arena) {
    (void)arena;
    p.room_id = m.room_id;
}

GetRoomBots from_pb(const hotel_bots_GetRoomBots& p) {
    GetRoomBots m;
    m.room_id = p.room_id;
    return m;
}

void to_pb(const Bot& m, hotel_bots_Bot& p, Arena& arena) {
    (void)arena;
    p.id = m.id;
    p.name = pb::str(m.name);
}

Bot from_pb(const hotel_bots_Bot& p) {
    Bot m;
    m.id = p.id;
    m.name = pb::str(p.name);
    return m;
}

void to_pb(const Bots& m, hotel_bots_Bots& p, Arena& arena) {
    p.bots_count = pb_size_t(m.bots.size());
    p.bots = arena.array<hotel_bots_Bot>(m.bots.size());
    for (size_t i = 0; i < m.bots.size(); i++)
        to_pb(m.bots[i], p.bots[i], arena);
}

Bots from_pb(const hotel_bots_Bots& p) {
    Bots m;
    m.bots.reserve(p.bots_count);
    for (pb_size_t i = 0; i < p.bots_count; i++) m.bots.push_back(from_pb(p.bots[i]));
    return m;
}

void to_pb(const EmptyInventory& m, hotel_bots_EmptyInventory& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

EmptyInventory from_pb(const hotel_bots_EmptyInventory& p) {
    EmptyInventory m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const ShowInventory& m, hotel_bots_ShowInventory& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

ShowInventory from_pb(const hotel_bots_ShowInventory& p) {
    ShowInventory m;
    m.user_id = p.user_id;
    return m;
}

bool Api::get_room_bots(const GetRoomBots& request, Then<Bots> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_bots_tag;
    r.module.bots.which_call = hotel_bots_Request_get_room_bots_tag;
    to_pb(request, r.module.bots.call.get_room_bots, arena);
    return pb::call<Bots>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Bots> {
        if (a.which_module != hotel_api_Answer_bots_tag || a.module.bots.which_result != hotel_bots_Answer_bots_tag)
            return std::nullopt;
        return from_pb(a.module.bots.result.bots);
    });
}

bool Api::empty_inventory(const EmptyInventory& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_bots_tag;
    r.module.bots.which_call = hotel_bots_Request_empty_inventory_tag;
    to_pb(request, r.module.bots.call.empty_inventory, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::show_inventory(const ShowInventory& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_bots_tag;
    r.module.bots.which_call = hotel_bots_Request_show_inventory_tag;
    to_pb(request, r.module.bots.call.show_inventory, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

void Api::dispatch(const hotel_bots_Event& event) const {
    (void)event;  // it sends none yet
}

}  // namespace hotel::api::bots

namespace hotel::bots_api {

namespace {

void put_bots(const ::hotel::api::bots::Bots& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_bots_tag;
    a.module.bots.which_result = hotel_bots_Answer_bots_tag;
    to_pb(value, a.module.bots.result.bots, arena);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_bots_Request& request) {
    switch (request.which_call) {
        case hotel_bots_Request_get_room_bots_tag:
            return get_room_bots(h, ::hotel::api::bots::from_pb(request.call.get_room_bots), api::Answer<::hotel::api::bots::Bots>(reply, put_bots));
        case hotel_bots_Request_empty_inventory_tag:
            return empty_inventory(h, ::hotel::api::bots::from_pb(request.call.empty_inventory), api::Answer<::hotel::api::bots::Done>(reply, nullptr));
        case hotel_bots_Request_show_inventory_tag:
            return show_inventory(h, ::hotel::api::bots::from_pb(request.call.show_inventory), api::Answer<::hotel::api::bots::Done>(reply, nullptr));
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::bots_api
