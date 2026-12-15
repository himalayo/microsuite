#include "hotel/api/api.hpp"

#include <algorithm>

#include "hotel/api/codec.hpp"
#include "hotel/api/services.hpp"
#include "hotel/commands/api.hpp"
#include "hotel/rooms/api.hpp"
#include "platform/platform.hpp"

namespace hotel::api {

namespace {
constexpr const char* TAG = "api";

Message encoded(const hotel_api_FromHotel& message) {
    auto bytes = std::make_shared<Bytes>();
    if (!encode(hotel_api_FromHotel_fields, &message, *bytes)) return nullptr;
    return bytes;
}
}  // namespace

void Reply::operator()(hotel_api_Answer answer) const {
    answer.id = id_;
    api_->deliver(client_, answer);
}

void Reply::status(hotel_api_Status status) const {
    hotel_api_Answer answer = hotel_api_Answer_init_zero;
    answer.status = status;
    (*this)(answer);
}

Api::~Api() {
    for (Entry& e : clients_) e.link->close();
}

ClientId Api::connect(std::shared_ptr<Link> link, Grants grants) {
    const ClientId id = next_++;
    // Woken from the client's side: the hotel comes for it on the game thread. A link closed by then (the client, or the hotel,
    // gone) is left alone: the hotel may not be there.
    link->on_hotel_wake([this, id, weak = std::weak_ptr<Link>(link)] {
        platform::post([this, id, weak] {
            const std::shared_ptr<Link> l = weak.lock();
            if (l && !l->closed()) take(id);
        });
    });
    clients_.push_back({id, std::move(link), std::move(grants), {}});
    return id;
}

void Api::disconnect(ClientId id) {
    const auto it = std::ranges::find(clients_, id, &Entry::id);
    if (it == clients_.end()) return;
    it->link->close();
    clients_.erase(it);
    for (const auto& forget : forgets_) forget(id);
}

bool Api::connected(ClientId id) const { return std::ranges::find(clients_, id, &Entry::id) != clients_.end(); }

Api::Entry* Api::find(ClientId id) {
    const auto it = std::ranges::find(clients_, id, &Entry::id);
    return it == clients_.end() ? nullptr : &*it;
}

void Api::take(ClientId id) {
    Entry* e = find(id);
    if (!e) return;
    const std::shared_ptr<Link> link = e->link;  // the entry may go while its messages are handled
    bool more = false;
    for (const Bytes& bytes : link->for_hotel(TAKEN_AT_ONCE, more)) {
        if (link->closed()) return;
        const Decoded<hotel_api_ToHotel> message(hotel_api_ToHotel_fields, bytes);
        if (!message.ok()) {
            LOGW(TAG, "client %u sent what is not a message: disconnected", unsigned(id));
            return disconnect(id);
        }
        handle(id, *message);
    }
    // The rest after whatever else waits; housekeeping, if the post is refused.
    if (more) platform::post([this, id, weak = std::weak_ptr<Link>(link)] {
        const std::shared_ptr<Link> l = weak.lock();
        if (l && !l->closed()) take(id);
    });
}

void Api::handle(ClientId from, const hotel_api_ToHotel& message) {
    switch (message.which_message) {
        case hotel_api_ToHotel_request_tag: return request(from, message.message.request);
        case hotel_api_ToHotel_subscribe_tag: {
            Entry* e = find(from);
            if (!e) return;
            const hotel_api_Subscribe& s = message.message.subscribe;
            for (pb_size_t i = 0; i < s.modules_count; i++)
                if (std::ranges::find(e->modules, s.modules[i]) == e->modules.end()) e->modules.push_back(s.modules[i]);
            return;
        }
        default: return;
    }
}

namespace {
// The call's field number in its module's Request: what a grant names.
uint32_t call_of(const hotel_api_Request& request) {
    switch (request.which_module) {
        case hotel_api_Request_rooms_tag: return request.module.rooms.which_call;
        case hotel_api_Request_users_tag: return request.module.users.which_call;
        case hotel_api_Request_inventory_tag: return request.module.inventory.which_call;
        case hotel_api_Request_bots_tag: return request.module.bots.which_call;
        case hotel_api_Request_pets_tag: return request.module.pets.which_call;
        case hotel_api_Request_settings_tag: return request.module.settings.which_call;
        case hotel_api_Request_commands_tag: return request.module.commands.which_call;
        case hotel_api_Request_wallet_tag: return request.module.wallet.which_call;
        case hotel_api_Request_moderation_tag: return request.module.moderation.which_call;
        default: return 0;
    }
}
}  // namespace

void Api::request(ClientId from, const hotel_api_Request& request) {
    const Reply reply{*this, from, request.id};
    const Entry* e = find(from);
    if (!e) return;
    if (!e->grants.allow(request.which_module, call_of(request))) {
        LOGW(TAG, "client %u asked for call %u of module %u, which it was not granted", unsigned(from), unsigned(call_of(request)),
             unsigned(request.which_module));
        return reply.status(hotel_api_Status_REFUSED);
    }
    switch (request.which_module) {
        case hotel_api_Request_rooms_tag: return rooms_api::serve(h_, reply, request.module.rooms);
        case hotel_api_Request_users_tag: return users_api::serve(h_, reply, request.module.users);
        case hotel_api_Request_inventory_tag: return inventory_api::serve(h_, reply, request.module.inventory);
        case hotel_api_Request_bots_tag: return bots_api::serve(h_, reply, request.module.bots);
        case hotel_api_Request_pets_tag: return pets_api::serve(h_, reply, request.module.pets);
        case hotel_api_Request_settings_tag: return settings_api::serve(h_, reply, request.module.settings);
        case hotel_api_Request_commands_tag: return commands_api::serve(h_, reply, request.module.commands);
        case hotel_api_Request_wallet_tag: return wallet_api::serve(h_, reply, request.module.wallet);
        case hotel_api_Request_moderation_tag: return moderation_api::serve(h_, reply, request.module.moderation);
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

void Api::put(Entry& e, const Message& message) {
    if (!message) {
        LOGW(TAG, "a message for client %u could not be encoded: dropped", unsigned(e.id));
        return;
    }
    if (e.behind || e.link->to_client(message)) return;
    // Not keeping up: disconnected once whatever is sending is done (it may be iterating the clients).
    LOGW(TAG, "client %u has %u messages waiting: disconnected", unsigned(e.id), unsigned(Link::MAX_QUEUED));
    e.behind = true;
    platform::post([this, weak = std::weak_ptr<Link>(e.link)] {
        const std::shared_ptr<Link> l = weak.lock();
        if (l && !l->closed()) drop_behind();
    });
}

void Api::drop_behind() {
    std::vector<ClientId> behind;
    for (const Entry& e : clients_)
        if (e.behind) behind.push_back(e.id);
    for (const ClientId id : behind) disconnect(id);
}

void Api::publish(const hotel_api_Event& event) {
    Message message;  // encoded once, for the first client that wants it
    for (Entry& e : clients_) {
        if (std::ranges::find(e.modules, uint32_t(event.which_module)) == e.modules.end()) continue;
        if (!message) {
            hotel_api_FromHotel from = hotel_api_FromHotel_init_zero;
            from.which_message = hotel_api_FromHotel_event_tag;
            from.message.event = event;
            message = encoded(from);
        }
        put(e, message);
    }
}

void Api::send(ClientId to, const hotel_api_Event& event) {
    Entry* e = find(to);
    if (!e) return;
    hotel_api_FromHotel from = hotel_api_FromHotel_init_zero;
    from.which_message = hotel_api_FromHotel_event_tag;
    from.message.event = event;
    put(*e, encoded(from));
}

void Api::deliver(ClientId to, const hotel_api_Answer& answer) {
    if (answer.id == 0) return;  // none wanted
    Entry* e = find(to);
    if (!e) return;
    hotel_api_FromHotel from = hotel_api_FromHotel_init_zero;
    from.which_message = hotel_api_FromHotel_answer_tag;
    from.message.answer = answer;
    put(*e, encoded(from));
}

void Api::housekeeping() {
    drop_behind();
    std::vector<ClientId> woken;
    for (const Entry& e : clients_)
        if (e.link->hotel_woken()) woken.push_back(e.id);
    for (const ClientId id : woken) take(id);
}

}  // namespace hotel::api
