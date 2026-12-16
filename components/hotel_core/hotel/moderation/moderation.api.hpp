// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/moderation/moderation.proto: change the .proto, not this.

// The moderation module's API (hotel/moderation): sanctions, as hAPI's Moderation service.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/api/typed.hpp"
#include "hotel/moderation/moderation.pb.h"

namespace hotel::api::moderation {

struct Done {};

struct Nothing {};

// Muted hotel-wide for seconds more, as Arcturus's Habbo.mute: told how long (FloodCounter, RemainingMute). REFUSED for a user
// whose rank may not be muted, NOT_FOUND for one offline.
struct Mute {
    int32_t user_id = 0;
    int32_t seconds = 0;
};

// No longer muted, hotel-wide or in the room they are in, as Arcturus's :unmute; told they may talk (FloodCounter).
struct Unmute {
    int32_t user_id = 0;
};

struct Unmuted {
    bool was_muted = false;
};

// Each struct to its nanopb form (pointing at it, and at what arena holds: both outlive the encoding), and back.
void to_pb(const Done& m, hotel_moderation_Done& p, Arena& arena);
Done from_pb(const hotel_moderation_Done& p);
void to_pb(const Nothing& m, hotel_moderation_Nothing& p, Arena& arena);
Nothing from_pb(const hotel_moderation_Nothing& p);
void to_pb(const Mute& m, hotel_moderation_Mute& p, Arena& arena);
Mute from_pb(const hotel_moderation_Mute& p);
void to_pb(const Unmute& m, hotel_moderation_Unmute& p, Arena& arena);
Unmute from_pb(const hotel_moderation_Unmute& p);
void to_pb(const Unmuted& m, hotel_moderation_Unmuted& p, Arena& arena);
Unmuted from_pb(const hotel_moderation_Unmuted& p);

// The moderation module's calls, each with what it answers (Done: its status alone). Every call of Request, under its name: the typed
// API (hotel/moderation/moderation.api.hpp, hotel/api/client.hpp) is written from it by scripts/gen_protos.sh.
class Api {
public:
    static constexpr uint32_t MODULE = hotel_api_Request_moderation_tag;  // Grants::module<Api>()

    explicit Api(Local& local) : local_(local) {}

    // Each call: false when the hotel would not take it (its queue is full, or the client is disconnected), and then is
    // not called. then gets the answer on the client's thread; none, and the answer is not waited for.

    // Muted hotel-wide for seconds more, as Arcturus's Habbo.mute: told how long (FloodCounter, RemainingMute). REFUSED for a user
    // whose rank may not be muted, NOT_FOUND for one offline.
    bool mute(const Mute& request, Then<Done> then = {}) const;
    // No longer muted, hotel-wide or in the room they are in, as Arcturus's :unmute; told they may talk (FloodCounter).
    bool unmute(const Unmute& request, Then<Unmuted> then = {}) const;

    // From now on, this module's events (those sent to every client that subscribed; some come unasked).
    bool subscribe() const { return local_.subscribe({hotel_api_Event_moderation_tag}); }

    // An event of this module, to its handler (Client calls it).
    void dispatch(const hotel_moderation_Event& event) const;

private:
    Local& local_;
};

}  // namespace hotel::api::moderation

namespace hotel::api {

template <>
struct CallOf<moderation::Mute> {
    static constexpr uint32_t module = hotel_api_Request_moderation_tag;
    static constexpr uint32_t call = hotel_moderation_Request_mute_tag;
};
template <>
struct CallOf<moderation::Unmute> {
    static constexpr uint32_t module = hotel_api_Request_moderation_tag;
    static constexpr uint32_t call = hotel_moderation_Request_unmute_tag;
};

}  // namespace hotel::api

namespace hotel {
struct Hotel;
}

namespace hotel::moderation_api {

// What the hotel serves (hotel/moderation/api.cpp defines each), on the game thread: the request, and where its
// answer goes (once, now or later).
void mute(Hotel& h, const ::hotel::api::moderation::Mute& request, api::Answer<::hotel::api::moderation::Done> answer);
void unmute(Hotel& h, const ::hotel::api::moderation::Unmute& request, api::Answer<::hotel::api::moderation::Unmuted> answer);

// A request to the module, to its handler (hotel/api/api.cpp calls it): BAD_REQUEST for a call it does not know.
void serve(Hotel& h, const api::Reply& reply, const hotel_moderation_Request& request);

}  // namespace hotel::moderation_api
