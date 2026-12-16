// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/bots/bots.proto: change the .proto, not this.

// The bots module's API (hotel/bots).
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/api/typed.hpp"
#include "hotel/bots/bots.pb.h"

namespace hotel::api::bots {

struct Done {};

struct Nothing {};

// The bots placed in a room.
struct GetRoomBots {
    int32_t room_id = 0;
};

struct Bot {
    int32_t id = 0;
    std::string name = {};
};

struct Bots {
    std::vector<Bot> bots = {};
};

// Every bot in the user's inventory gone, for good. Nothing is sent.
struct EmptyInventory {
    int32_t user_id = 0;
};

// The user's bot inventory sent to them (InventoryBots).
struct ShowInventory {
    int32_t user_id = 0;
};

// Each struct to its nanopb form (pointing at it, and at what arena holds: both outlive the encoding), and back.
void to_pb(const Done& m, hotel_bots_Done& p, Arena& arena);
Done from_pb(const hotel_bots_Done& p);
void to_pb(const Nothing& m, hotel_bots_Nothing& p, Arena& arena);
Nothing from_pb(const hotel_bots_Nothing& p);
void to_pb(const GetRoomBots& m, hotel_bots_GetRoomBots& p, Arena& arena);
GetRoomBots from_pb(const hotel_bots_GetRoomBots& p);
void to_pb(const Bot& m, hotel_bots_Bot& p, Arena& arena);
Bot from_pb(const hotel_bots_Bot& p);
void to_pb(const Bots& m, hotel_bots_Bots& p, Arena& arena);
Bots from_pb(const hotel_bots_Bots& p);
void to_pb(const EmptyInventory& m, hotel_bots_EmptyInventory& p, Arena& arena);
EmptyInventory from_pb(const hotel_bots_EmptyInventory& p);
void to_pb(const ShowInventory& m, hotel_bots_ShowInventory& p, Arena& arena);
ShowInventory from_pb(const hotel_bots_ShowInventory& p);

// The bots module's calls, each with what it answers (Done: its status alone). Every call of Request, under its name: the typed
// API (hotel/bots/bots.api.hpp, hotel/api/client.hpp) is written from it by scripts/gen_protos.sh.
class Api {
public:
    static constexpr uint32_t MODULE = hotel_api_Request_bots_tag;  // Grants::module<Api>()

    explicit Api(Local& local) : local_(local) {}

    // Each call: false when the hotel would not take it (its queue is full, or the client is disconnected), and then is
    // not called. then gets the answer on the client's thread; none, and the answer is not waited for.

    // The bots placed in a room.
    bool get_room_bots(const GetRoomBots& request, Then<Bots> then = {}) const;
    // Every bot in the user's inventory gone, for good. Nothing is sent.
    bool empty_inventory(const EmptyInventory& request, Then<Done> then = {}) const;
    // The user's bot inventory sent to them (InventoryBots).
    bool show_inventory(const ShowInventory& request, Then<Done> then = {}) const;

    // From now on, this module's events (those sent to every client that subscribed; some come unasked).
    bool subscribe() const { return local_.subscribe({hotel_api_Event_bots_tag}); }

    // An event of this module, to its handler (Client calls it).
    void dispatch(const hotel_bots_Event& event) const;

private:
    Local& local_;
};

}  // namespace hotel::api::bots

namespace hotel::api {

template <>
struct CallOf<bots::GetRoomBots> {
    static constexpr uint32_t module = hotel_api_Request_bots_tag;
    static constexpr uint32_t call = hotel_bots_Request_get_room_bots_tag;
};
template <>
struct CallOf<bots::EmptyInventory> {
    static constexpr uint32_t module = hotel_api_Request_bots_tag;
    static constexpr uint32_t call = hotel_bots_Request_empty_inventory_tag;
};
template <>
struct CallOf<bots::ShowInventory> {
    static constexpr uint32_t module = hotel_api_Request_bots_tag;
    static constexpr uint32_t call = hotel_bots_Request_show_inventory_tag;
};

}  // namespace hotel::api

namespace hotel {
struct Hotel;
}

namespace hotel::bots_api {

// What the hotel serves (hotel/bots/api.cpp defines each), on the game thread: the request, and where its
// answer goes (once, now or later).
void get_room_bots(Hotel& h, const ::hotel::api::bots::GetRoomBots& request, api::Answer<::hotel::api::bots::Bots> answer);
void empty_inventory(Hotel& h, const ::hotel::api::bots::EmptyInventory& request, api::Answer<::hotel::api::bots::Done> answer);
void show_inventory(Hotel& h, const ::hotel::api::bots::ShowInventory& request, api::Answer<::hotel::api::bots::Done> answer);

// A request to the module, to its handler (hotel/api/api.cpp calls it): BAD_REQUEST for a call it does not know.
void serve(Hotel& h, const api::Reply& reply, const hotel_bots_Request& request);

}  // namespace hotel::bots_api
