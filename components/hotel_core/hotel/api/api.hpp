// The hotel's API: the one way in for what is not the hotel itself (its chat commands, wired, a process on a socket). Each module
// says what it does, answers and has happen in its own .proto (hotel/<module>/<module>.proto); hotel/api/api.proto wraps them in a
// Request, an Answer and an Event. A client connects, sends Requests, and is sent the Answers and the Events of the modules it
// subscribed to; a module that holds something for a client (a line it intercepts) sends that client alone an Event.
//
// The hotel and its clients never call each other. Each client has a Link (link.hpp), two bounded queues of encoded messages: the
// hotel puts its answers and events on it and goes on, and takes the client's requests off it on the game thread, a few at a time,
// so a client that floods it waits its turn. A client that does not keep up with what it is sent (its queue fills) is
// disconnected, as a slow WebSocket is. Clients run wherever their Link is read: their own thread (local.hpp), or a socket.
//
// Modules handle requests on the game thread, and must not block there: what they ask Redis for, they answer once it answers.
//
// What a client may ask is what it was granted when it connected (Grants), as hAPI grants each plugin its capabilities: a module's
// every call, or some of them. Anything else is REFUSED, whatever the user it acts for may do. Reading is cheap to grant; what moves
// value, speaks to the whole hotel or sanctions users is for the clients that need it (the staff's commands, the remote console).
#pragma once

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

#include "hotel/api/api.pb.h"
#include "hotel/api/link.hpp"

namespace hotel {

struct Hotel;

namespace api {

using ClientId = uint32_t;  // never 0, never reused

// Each call, by its request (users::GetUser...): its module's field number in api.proto's Request, and its call's in the module's
// Request. Written for every call in hotel/<module>/<module>.api.hpp.
template <typename Request>
struct CallOf;

// What a client may ask: modules, or calls of them. None, unless granted.
//   Grants().module<users::Api>().allow<rooms::GetRoom, rooms::Whisper>()
class Grants {
public:
    // Every call of the module (its Api, from <module>.api.hpp).
    template <typename Module>
    Grants& module() {
        return module(Module::MODULE);
    }
    // These calls, by their requests.
    template <typename... Requests>
    Grants& allow() {
        (calls(CallOf<Requests>::module, {CallOf<Requests>::call}), ...);
        return *this;
    }

    static Grants all() {
        Grants g;
        g.all_ = true;
        return g;
    }
    // By field numbers (hotel_api_Request_rooms_tag, hotel_rooms_Request_whisper_tag...): what the typed ones above come to.
    Grants& module(uint32_t module) {
        granted_.push_back({module, 0});
        return *this;
    }
    // These calls of the module.
    Grants& calls(uint32_t module, std::initializer_list<uint32_t> calls) {
        for (const uint32_t call : calls) granted_.push_back({module, call});
        return *this;
    }
    bool allow(uint32_t module, uint32_t call) const {
        if (all_) return true;
        for (const auto& [m, c] : granted_)
            if (m == module && (c == 0 || c == call)) return true;
        return false;
    }

private:
    bool all_ = false;
    std::vector<std::pair<uint32_t, uint32_t>> granted_;  // call 0: all of the module's
};

class Api;

// Where a request's answer goes: the client that asked, with its request's id. A request is answered once, now or later; a reply
// to a client that has gone since goes nowhere. The answer's strings and lists need only last the call: it is encoded then.
class Reply {
public:
    Reply(Api& api, ClientId client, uint32_t id) : api_(&api), client_(client), id_(id) {}
    // The answer, with this request's id (and OK, unless it says otherwise).
    void operator()(hotel_api_Answer answer) const;
    // An answer that is only a status: NOT_FOUND, REFUSED...; OK for a request done that has nothing to say.
    void status(hotel_api_Status status) const;
    ClientId client() const { return client_; }

private:
    Api* api_;
    ClientId client_;
    uint32_t id_;
};

class Api {
public:
    static constexpr size_t TAKEN_AT_ONCE = 16;  // a client's requests handled before the hotel does anything else

    explicit Api(Hotel& h) : h_(h) {}
    ~Api();  // every link closed
    Api(const Api&) = delete;
    Api& operator=(const Api&) = delete;

    // Game thread. The client's side of the link may then send what it was granted.
    ClientId connect(std::shared_ptr<Link> link, Grants grants);
    // Its link is closed, and each module forgets what it kept for it (on_disconnect).
    void disconnect(ClientId id);
    bool connected(ClientId id) const;

    // An event, to every client that subscribed to its module.
    void publish(const hotel_api_Event& event);
    // An event to this client alone, whatever it subscribed to.
    void send(ClientId to, const hotel_api_Event& event);
    // Called after each disconnect, for a module to forget the client.
    void on_disconnect(std::function<void(ClientId)> forget) { forgets_.push_back(std::move(forget)); }

    // Once a second: what a lost wake left waiting is taken, and the clients that could not keep up are disconnected.
    void housekeeping();

private:
    friend class Reply;
    struct Entry {
        ClientId id;
        std::shared_ptr<Link> link;
        Grants grants;
        std::vector<uint32_t> modules;
        bool behind = false;  // its queue was full: disconnected at once (or at housekeeping)
    };
    Entry* find(ClientId id);
    void take(ClientId id);  // what the client sent, TAKEN_AT_ONCE of it, and the rest posted
    void handle(ClientId from, const hotel_api_ToHotel& message);
    void request(ClientId from, const hotel_api_Request& request);
    void deliver(ClientId to, const hotel_api_Answer& answer);
    void put(Entry& e, const Message& message);
    void drop_behind();
    Hotel& h_;
    std::vector<Entry> clients_;
    std::vector<std::function<void(ClientId)>> forgets_;
    ClientId next_ = 1;
};

}  // namespace api
}  // namespace hotel
