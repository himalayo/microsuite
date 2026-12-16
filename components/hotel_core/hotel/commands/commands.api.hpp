// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/commands/commands.proto: change the .proto, not this.

// The commands module's API (hotel/commands): chat commands, as hAPI's Commands service has them. A client registers each command it
// serves; the hotel reads every line said in a room (not whispered) that starts with ':', matches its first word against every
// registered key whatever its case, checks that the user may use the command, holds the line, tells the room the user stopped
// typing, and sends the client that registered it an Invoked. The line stays held until that client gives its Outcome: taken (never
// said), a reply (whispered to the user, and taken), or said after all, as Arcturus's handle returning false. A client that does not
// answer within rooms' HELD_US, or is gone, has its lines said. Anything that is no command a user may use is said.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/api/typed.hpp"
#include "hotel/commands/commands.pb.h"

namespace hotel::api::commands {

struct Done {};

// A command, matched after those registered before it. REFUSED when one of its keys is another command's, or it has none.
struct Register {
    std::vector<std::string> keys = {};  // its name first, then its aliases
    // Who may use it: a permission the hotel has (the permissions table's cmd_* columns), or for one it does not, default_ranks. Empty:
    // everyone, and Available does not list it.
    std::string permission = {};
    // For a permission the hotel does not have, as a plugin declares its own: one character per rank, from rank 1, '0' no, '1' yes, '2'
    // only where the user has rights in the room. Empty: no one.
    std::string default_ranks = {};
};

// The commands with a permission that the user's rank has (anywhere, or where they have rights), in the order registered: what
// Arcturus's :commands lists.
struct Available {
    int32_t user_id = 0;
};

struct Command {
    std::string permission = {};
    std::vector<std::string> keys = {};
};

struct Commands {
    std::vector<Command> commands = {};
};

// A command line, held. words: the line after its ':', split as Arcturus splits it (Java's String.split(" "): each single space,
// trailing empty words dropped), the key as said first.
struct Invoked {
    uint32_t line_id = 0;
    int32_t user_id = 0;
    int32_t room_id = 0;
    int32_t rank = 0;
    std::vector<std::string> words = {};
};

// What becomes of an Invoked line.
struct Outcome {
    enum class Kind : int32_t {
        TAKEN = hotel_commands_Outcome_Kind_TAKEN,
        SAID = hotel_commands_Outcome_Kind_SAID,
        REPLY = hotel_commands_Outcome_Kind_REPLY,
    };
    uint32_t line_id = 0;
    Kind kind = Kind{};
    std::string reply = {};
};

// Each struct to its nanopb form (pointing at it, and at what arena holds: both outlive the encoding), and back.
void to_pb(const Done& m, hotel_commands_Done& p, Arena& arena);
Done from_pb(const hotel_commands_Done& p);
void to_pb(const Register& m, hotel_commands_Register& p, Arena& arena);
Register from_pb(const hotel_commands_Register& p);
void to_pb(const Available& m, hotel_commands_Available& p, Arena& arena);
Available from_pb(const hotel_commands_Available& p);
void to_pb(const Command& m, hotel_commands_Command& p, Arena& arena);
Command from_pb(const hotel_commands_Command& p);
void to_pb(const Commands& m, hotel_commands_Commands& p, Arena& arena);
Commands from_pb(const hotel_commands_Commands& p);
void to_pb(const Invoked& m, hotel_commands_Invoked& p, Arena& arena);
Invoked from_pb(const hotel_commands_Invoked& p);
void to_pb(const Outcome& m, hotel_commands_Outcome& p, Arena& arena);
Outcome from_pb(const hotel_commands_Outcome& p);

// The commands module's calls, each with what it answers (Done: its status alone). Every call of Request, under its name: the typed
// API (hotel/commands/commands.api.hpp, hotel/api/client.hpp) is written from it by scripts/gen_protos.sh.
class Api {
public:
    static constexpr uint32_t MODULE = hotel_api_Request_commands_tag;  // Grants::module<Api>()

    explicit Api(Local& local) : local_(local) {}

    // Each call: false when the hotel would not take it (its queue is full, or the client is disconnected), and then is
    // not called. then gets the answer on the client's thread; none, and the answer is not waited for.

    // A command, matched after those registered before it. REFUSED when one of its keys is another command's, or it has none.
    bool register_command(const Register& request, Then<Done> then = {}) const;
    // The commands with a permission that the user's rank has (anywhere, or where they have rights), in the order registered: what
    // Arcturus's :commands lists.
    bool available(const Available& request, Then<Commands> then = {}) const;
    // What becomes of an Invoked line.
    bool outcome(const Outcome& request, Then<Done> then = {}) const;

    // From now on, this module's events (those sent to every client that subscribed; some come unasked).
    bool subscribe() const { return local_.subscribe({hotel_api_Event_commands_tag}); }
    // A command line, held. words: the line after its ':', split as Arcturus splits it (Java's String.split(" "): each single space,
    // trailing empty words dropped), the key as said first.
    void on_invoked(std::function<void(const Invoked&)> f) { on_invoked_ = std::move(f); }

    // An event of this module, to its handler (Client calls it).
    void dispatch(const hotel_commands_Event& event) const;

private:
    Local& local_;
    std::function<void(const Invoked&)> on_invoked_;
};

// The module's events, from the hotel: to every client that subscribed to the module, or to one.
void publish(::hotel::api::Api& api, const Invoked& event);
void send(::hotel::api::Api& api, ClientId to, const Invoked& event);

}  // namespace hotel::api::commands

namespace hotel::api {

template <>
struct CallOf<commands::Register> {
    static constexpr uint32_t module = hotel_api_Request_commands_tag;
    static constexpr uint32_t call = hotel_commands_Request_register_command_tag;
};
template <>
struct CallOf<commands::Available> {
    static constexpr uint32_t module = hotel_api_Request_commands_tag;
    static constexpr uint32_t call = hotel_commands_Request_available_tag;
};
template <>
struct CallOf<commands::Outcome> {
    static constexpr uint32_t module = hotel_api_Request_commands_tag;
    static constexpr uint32_t call = hotel_commands_Request_outcome_tag;
};

}  // namespace hotel::api

namespace hotel {
struct Hotel;
}

namespace hotel::commands_api {

// What the hotel serves (hotel/commands/api.cpp defines each), on the game thread: the request, and where its
// answer goes (once, now or later).
void register_command(Hotel& h, const ::hotel::api::commands::Register& request, api::Answer<::hotel::api::commands::Done> answer);
void available(Hotel& h, const ::hotel::api::commands::Available& request, api::Answer<::hotel::api::commands::Commands> answer);
void outcome(Hotel& h, const ::hotel::api::commands::Outcome& request, api::Answer<::hotel::api::commands::Done> answer);

// A request to the module, to its handler (hotel/api/api.cpp calls it): BAD_REQUEST for a call it does not know.
void serve(Hotel& h, const api::Reply& reply, const hotel_commands_Request& request);

}  // namespace hotel::commands_api
