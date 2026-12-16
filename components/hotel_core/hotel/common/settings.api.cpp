// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/common/settings.proto: change the .proto, not this.

#include "hotel/common/settings.api.hpp"

namespace hotel::api::settings {

void to_pb(const Done& m, hotel_settings_Done& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Done from_pb(const hotel_settings_Done& p) {
    (void)p;
    Done m;
    return m;
}

void to_pb(const Nothing& m, hotel_settings_Nothing& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Nothing from_pb(const hotel_settings_Nothing& p) {
    (void)p;
    Nothing m;
    return m;
}

void to_pb(const GetSettings& m, hotel_settings_GetSettings& p, Arena& arena) {
    p.keys_count = pb_size_t(m.keys.size());
    p.keys = arena.array<char*>(m.keys.size());
    for (size_t i = 0; i < m.keys.size(); i++)
        p.keys[i] = pb::str(m.keys[i]);
}

GetSettings from_pb(const hotel_settings_GetSettings& p) {
    GetSettings m;
    m.keys.reserve(p.keys_count);
    for (pb_size_t i = 0; i < p.keys_count; i++) m.keys.push_back(pb::str(p.keys[i]));
    return m;
}

void to_pb(const GetTexts& m, hotel_settings_GetTexts& p, Arena& arena) {
    p.keys_count = pb_size_t(m.keys.size());
    p.keys = arena.array<char*>(m.keys.size());
    for (size_t i = 0; i < m.keys.size(); i++)
        p.keys[i] = pb::str(m.keys[i]);
}

GetTexts from_pb(const hotel_settings_GetTexts& p) {
    GetTexts m;
    m.keys.reserve(p.keys_count);
    for (pb_size_t i = 0; i < p.keys_count; i++) m.keys.push_back(pb::str(p.keys[i]));
    return m;
}

void to_pb(const Value& m, hotel_settings_Value& p, Arena& arena) {
    (void)arena;
    p.key = pb::str(m.key);
    p.value = pb::str(m.value);
}

Value from_pb(const hotel_settings_Value& p) {
    Value m;
    m.key = pb::str(p.key);
    m.value = pb::str(p.value);
    return m;
}

void to_pb(const Values& m, hotel_settings_Values& p, Arena& arena) {
    p.values_count = pb_size_t(m.values.size());
    p.values = arena.array<hotel_settings_Value>(m.values.size());
    for (size_t i = 0; i < m.values.size(); i++)
        to_pb(m.values[i], p.values[i], arena);
}

Values from_pb(const hotel_settings_Values& p) {
    Values m;
    m.values.reserve(p.values_count);
    for (pb_size_t i = 0; i < p.values_count; i++) m.values.push_back(from_pb(p.values[i]));
    return m;
}

bool Api::get_settings(const GetSettings& request, Then<Values> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_settings_tag;
    r.module.settings.which_call = hotel_settings_Request_get_settings_tag;
    to_pb(request, r.module.settings.call.get_settings, arena);
    return pb::call<Values>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Values> {
        if (a.which_module != hotel_api_Answer_settings_tag || a.module.settings.which_result != hotel_settings_Answer_values_tag)
            return std::nullopt;
        return from_pb(a.module.settings.result.values);
    });
}

bool Api::get_texts(const GetTexts& request, Then<Values> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_settings_tag;
    r.module.settings.which_call = hotel_settings_Request_get_texts_tag;
    to_pb(request, r.module.settings.call.get_texts, arena);
    return pb::call<Values>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Values> {
        if (a.which_module != hotel_api_Answer_settings_tag || a.module.settings.which_result != hotel_settings_Answer_values_tag)
            return std::nullopt;
        return from_pb(a.module.settings.result.values);
    });
}

void Api::dispatch(const hotel_settings_Event& event) const {
    (void)event;  // it sends none yet
}

}  // namespace hotel::api::settings

namespace hotel::settings_api {

namespace {

void put_values(const ::hotel::api::settings::Values& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_settings_tag;
    a.module.settings.which_result = hotel_settings_Answer_values_tag;
    to_pb(value, a.module.settings.result.values, arena);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_settings_Request& request) {
    switch (request.which_call) {
        case hotel_settings_Request_get_settings_tag:
            return get_settings(h, ::hotel::api::settings::from_pb(request.call.get_settings), api::Answer<::hotel::api::settings::Values>(reply, put_values));
        case hotel_settings_Request_get_texts_tag:
            return get_texts(h, ::hotel::api::settings::from_pb(request.call.get_texts), api::Answer<::hotel::api::settings::Values>(reply, put_values));
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::settings_api
