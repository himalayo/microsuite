// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/commands/commands.proto: change the .proto, not this.

#include "hotel/commands/commands.api.hpp"

namespace hotel::api::commands {

void to_pb(const Done& m, hotel_commands_Done& p, Arena& arena) {
    (void)m;
    (void)p;
    (void)arena;
}

Done from_pb(const hotel_commands_Done& p) {
    (void)p;
    Done m;
    return m;
}

void to_pb(const Register& m, hotel_commands_Register& p, Arena& arena) {
    p.keys_count = pb_size_t(m.keys.size());
    p.keys = arena.array<char*>(m.keys.size());
    for (size_t i = 0; i < m.keys.size(); i++)
        p.keys[i] = pb::str(m.keys[i]);
    p.permission = pb::str(m.permission);
    p.default_ranks = pb::str(m.default_ranks);
}

Register from_pb(const hotel_commands_Register& p) {
    Register m;
    m.keys.reserve(p.keys_count);
    for (pb_size_t i = 0; i < p.keys_count; i++) m.keys.push_back(pb::str(p.keys[i]));
    m.permission = pb::str(p.permission);
    m.default_ranks = pb::str(p.default_ranks);
    return m;
}

void to_pb(const Available& m, hotel_commands_Available& p, Arena& arena) {
    (void)arena;
    p.user_id = m.user_id;
}

Available from_pb(const hotel_commands_Available& p) {
    Available m;
    m.user_id = p.user_id;
    return m;
}

void to_pb(const Command& m, hotel_commands_Command& p, Arena& arena) {
    p.permission = pb::str(m.permission);
    p.keys_count = pb_size_t(m.keys.size());
    p.keys = arena.array<char*>(m.keys.size());
    for (size_t i = 0; i < m.keys.size(); i++)
        p.keys[i] = pb::str(m.keys[i]);
}

Command from_pb(const hotel_commands_Command& p) {
    Command m;
    m.permission = pb::str(p.permission);
    m.keys.reserve(p.keys_count);
    for (pb_size_t i = 0; i < p.keys_count; i++) m.keys.push_back(pb::str(p.keys[i]));
    return m;
}

void to_pb(const Commands& m, hotel_commands_Commands& p, Arena& arena) {
    p.commands_count = pb_size_t(m.commands.size());
    p.commands = arena.array<hotel_commands_Command>(m.commands.size());
    for (size_t i = 0; i < m.commands.size(); i++)
        to_pb(m.commands[i], p.commands[i], arena);
}

Commands from_pb(const hotel_commands_Commands& p) {
    Commands m;
    m.commands.reserve(p.commands_count);
    for (pb_size_t i = 0; i < p.commands_count; i++) m.commands.push_back(from_pb(p.commands[i]));
    return m;
}

void to_pb(const Invoked& m, hotel_commands_Invoked& p, Arena& arena) {
    p.line_id = m.line_id;
    p.user_id = m.user_id;
    p.room_id = m.room_id;
    p.rank = m.rank;
    p.words_count = pb_size_t(m.words.size());
    p.words = arena.array<char*>(m.words.size());
    for (size_t i = 0; i < m.words.size(); i++)
        p.words[i] = pb::str(m.words[i]);
}

Invoked from_pb(const hotel_commands_Invoked& p) {
    Invoked m;
    m.line_id = p.line_id;
    m.user_id = p.user_id;
    m.room_id = p.room_id;
    m.rank = p.rank;
    m.words.reserve(p.words_count);
    for (pb_size_t i = 0; i < p.words_count; i++) m.words.push_back(pb::str(p.words[i]));
    return m;
}

void to_pb(const Outcome& m, hotel_commands_Outcome& p, Arena& arena) {
    (void)arena;
    p.line_id = m.line_id;
    p.kind = hotel_commands_Outcome_Kind(m.kind);
    p.reply = pb::str(m.reply);
}

Outcome from_pb(const hotel_commands_Outcome& p) {
    Outcome m;
    m.line_id = p.line_id;
    m.kind = Outcome::Kind(p.kind);
    m.reply = pb::str(p.reply);
    return m;
}

bool Api::register_command(const Register& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_commands_tag;
    r.module.commands.which_call = hotel_commands_Request_register_command_tag;
    to_pb(request, r.module.commands.call.register_command, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

bool Api::available(const Available& request, Then<Commands> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_commands_tag;
    r.module.commands.which_call = hotel_commands_Request_available_tag;
    to_pb(request, r.module.commands.call.available, arena);
    return pb::call<Commands>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<Commands> {
        if (a.which_module != hotel_api_Answer_commands_tag || a.module.commands.which_result != hotel_commands_Answer_commands_tag)
            return std::nullopt;
        return from_pb(a.module.commands.result.commands);
    });
}

bool Api::outcome(const Outcome& request, Then<Done> then) const {
    Arena arena;
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_commands_tag;
    r.module.commands.which_call = hotel_commands_Request_outcome_tag;
    to_pb(request, r.module.commands.call.outcome, arena);
    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> { return Done{}; });
}

void Api::dispatch(const hotel_commands_Event& event) const {
    switch (event.which_event) {
        case hotel_commands_Event_invoked_tag:
            if (on_invoked_) on_invoked_(from_pb(event.event.invoked));
            return;
        default: return;
    }
}

namespace {
hotel_api_Event event_of(const Invoked& event, Arena& arena) {
    hotel_api_Event e = hotel_api_Event_init_zero;
    e.which_module = hotel_api_Event_commands_tag;
    e.module.commands.which_event = hotel_commands_Event_invoked_tag;
    to_pb(event, e.module.commands.event.invoked, arena);
    return e;
}
}  // namespace

void publish(::hotel::api::Api& api, const Invoked& event) {
    Arena arena;
    api.publish(event_of(event, arena));
}

void send(::hotel::api::Api& api, ClientId to, const Invoked& event) {
    Arena arena;
    api.send(to, event_of(event, arena));
}

}  // namespace hotel::api::commands

namespace hotel::commands_api {

namespace {

void put_commands(const ::hotel::api::commands::Commands& value, hotel_api_Answer& a, api::Arena& arena) {
    a.which_module = hotel_api_Answer_commands_tag;
    a.module.commands.which_result = hotel_commands_Answer_commands_tag;
    to_pb(value, a.module.commands.result.commands, arena);
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_commands_Request& request) {
    switch (request.which_call) {
        case hotel_commands_Request_register_command_tag:
            return register_command(h, ::hotel::api::commands::from_pb(request.call.register_command), api::Answer<::hotel::api::commands::Done>(reply, nullptr));
        case hotel_commands_Request_available_tag:
            return available(h, ::hotel::api::commands::from_pb(request.call.available), api::Answer<::hotel::api::commands::Commands>(reply, put_commands));
        case hotel_commands_Request_outcome_tag:
            return outcome(h, ::hotel::api::commands::from_pb(request.call.outcome), api::Answer<::hotel::api::commands::Done>(reply, nullptr));
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::commands_api
