// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/pets/pets.proto: change the .proto, not this.

#include "hotel/pets/pets.api.hpp"

namespace hotel::api::pets {

void to_pb(const Done& m, hotel_pets_Done& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Done from_pb(const hotel_pets_Done& p) {
    (void)p;
    Done m;
    return m;
}

void to_pb(const Nothing& m, hotel_pets_Nothing& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Nothing from_pb(const hotel_pets_Nothing& p) {
    (void)p;
    Nothing m;
    return m;
}

void to_pb(const EmptyInventory& m, hotel_pets_EmptyInventory& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

EmptyInventory from_pb(const hotel_pets_EmptyInventory& p) {
    EmptyInventory m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const ShowInventory& m, hotel_pets_ShowInventory& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

ShowInventory from_pb(const hotel_pets_ShowInventory& p) {
    ShowInventory m;
    m.user_id = p.user_id;
    return m;
}

bool Api::empty_inventory(const EmptyInventory& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_pets_tag;
    r.module.pets.which_call = hotel_pets_Request_empty_inventory_tag;
    to_pb(request, r.module.pets.call.empty_inventory, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::show_inventory(const ShowInventory& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_pets_tag;
    r.module.pets.which_call = hotel_pets_Request_show_inventory_tag;
    to_pb(request, r.module.pets.call.show_inventory, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

void Api::dispatch(const hotel_pets_Event& event) const {
    (void)event;  // it sends none yet
}

}  // namespace hotel::api::pets

namespace hotel::pets_api {

namespace {

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_pets_Request& request) {
    switch (request.which_call) {
        case hotel_pets_Request_empty_inventory_tag:
            return empty_inventory(h, ::hotel::api::pets::from_pb(request.call.empty_inventory), api::Answer<::hotel::api::pets::Done>(reply, nullptr));
        case hotel_pets_Request_show_inventory_tag:
            return show_inventory(h, ::hotel::api::pets::from_pb(request.call.show_inventory), api::Answer<::hotel::api::pets::Done>(reply, nullptr));
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::pets_api
