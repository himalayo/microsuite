// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/moderation/moderation.proto: change the .proto, not this.

#include "hotel/moderation/moderation.api.hpp"

namespace hotel::api::moderation {

void to_pb(const Done& m, hotel_moderation_Done& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Done from_pb(const hotel_moderation_Done& p) {
    (void)p;
    Done m;
    return m;
}

void to_pb(const Nothing& m, hotel_moderation_Nothing& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Nothing from_pb(const hotel_moderation_Nothing& p) {
    (void)p;
    Nothing m;
    return m;
}

void to_pb(const Mute& m, hotel_moderation_Mute& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
    p.seconds = m.seconds;
}

Mute from_pb(const hotel_moderation_Mute& p) {
    Mute m;
    m.user_id = p.user_id;
    m.seconds = p.seconds;
    return m;
}

void to_pb(const Unmute& m, hotel_moderation_Unmute& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

Unmute from_pb(const hotel_moderation_Unmute& p) {
    Unmute m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const Unmuted& m, hotel_moderation_Unmuted& p, Arena& arena) {
    (void)arena;
    p.was_muted = m.was_muted;
}

Unmuted from_pb(const hotel_moderation_Unmuted& p) {
    Unmuted m;
    m.was_muted = p.was_muted;
    return m;
}

bool Api::mute(const Mute& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_moderation_tag;
    r.module.moderation.which_call = hotel_moderation_Request_mute_tag;
    to_pb(request, r.module.moderation.call.mute, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::unmute(const Unmute& request, Then<Unmuted> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_moderation_tag;
    r.module.moderation.which_call = hotel_moderation_Request_unmute_tag;
    to_pb(request, r.module.moderation.call.unmute, arena);
    return pb::call<Unmuted>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Unmuted> {
        if (a.which_module != hotel_api_Answer_moderation_tag || a.module.moderation.which_result != hotel_moderation_Answer_unmuted_tag)
            return std::nullopt;
        return from_pb(a.module.moderation.result.unmuted);
    });
}

void Api::dispatch(const hotel_moderation_Event& event) const {
    (void)event;  // it sends none yet
}

}  // namespace hotel::api::moderation

namespace hotel::moderation_api {

namespace {

void put_unmuted(const ::hotel::api::moderation::Unmuted& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_moderation_tag;
    a.module.moderation.which_result = hotel_moderation_Answer_unmuted_tag;
    to_pb(value, a.module.moderation.result.unmuted, arena);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_moderation_Request& request) {
    switch (request.which_call) {
        case hotel_moderation_Request_mute_tag:
            return mute(h, ::hotel::api::moderation::from_pb(request.call.mute), api::Answer<::hotel::api::moderation::Done>(reply, nullptr));
        case hotel_moderation_Request_unmute_tag:
            return unmute(h, ::hotel::api::moderation::from_pb(request.call.unmute), api::Answer<::hotel::api::moderation::Unmuted>(reply, put_unmuted));
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::moderation_api
