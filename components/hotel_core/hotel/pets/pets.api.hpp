// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/pets/pets.proto: change the .proto, not this.

// The pets module's API (hotel/pets).
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/api/typed.hpp"
#include "hotel/pets/pets.pb.h"

namespace hotel::api::pets {

struct Done {};

struct Nothing {};

// Every pet in the user's inventory gone, for good. Nothing is sent.
struct EmptyInventory {
    int32_t user_id = 0;
};

// The user's pet inventory sent to them (InventoryPets).
struct ShowInventory {
    int32_t user_id = 0;
};

// Each struct to its nanopb form (pointing at it, and at what arena holds: both outlive the encoding), and back.
void to_pb(const Done& m, hotel_pets_Done& p, Arena& arena);
Done from_pb(const hotel_pets_Done& p);
void to_pb(const Nothing& m, hotel_pets_Nothing& p, Arena& arena);
Nothing from_pb(const hotel_pets_Nothing& p);
void to_pb(const EmptyInventory& m, hotel_pets_EmptyInventory& p, Arena& arena);
EmptyInventory from_pb(const hotel_pets_EmptyInventory& p);
void to_pb(const ShowInventory& m, hotel_pets_ShowInventory& p, Arena& arena);
ShowInventory from_pb(const hotel_pets_ShowInventory& p);

// The pets module's calls, each with what it answers (Done: its status alone). Every call of Request, under its name: the typed
// API (hotel/pets/pets.api.hpp, hotel/api/client.hpp) is written from it by scripts/gen_protos.sh.
class Api {
public:
    static constexpr uint32_t MODULE = hotel_api_Request_pets_tag;  // Grants::module<Api>()

    explicit Api(Local& local) : local_(local) {}

    // Each call: false when the hotel would not take it (its queue is full, or the client is disconnected), and then is
    // not called. then gets the answer on the client's thread; none, and the answer is not waited for.

    // Every pet in the user's inventory gone, for good. Nothing is sent.
    bool empty_inventory(const EmptyInventory& request, Then<Done> then = {}) const;
    // The user's pet inventory sent to them (InventoryPets).
    bool show_inventory(const ShowInventory& request, Then<Done> then = {}) const;

    // From now on, this module's events (those sent to every client that subscribed; some come unasked).
    bool subscribe() const { return local_.subscribe({hotel_api_Event_pets_tag}); }

    // An event of this module, to its handler (Client calls it).
    void dispatch(const hotel_pets_Event& event) const;

private:
    Local& local_;
};

}  // namespace hotel::api::pets

namespace hotel::api {

template <>
struct CallOf<pets::EmptyInventory> {
    static constexpr uint32_t module = hotel_api_Request_pets_tag;
    static constexpr uint32_t call = hotel_pets_Request_empty_inventory_tag;
};
template <>
struct CallOf<pets::ShowInventory> {
    static constexpr uint32_t module = hotel_api_Request_pets_tag;
    static constexpr uint32_t call = hotel_pets_Request_show_inventory_tag;
};

}  // namespace hotel::api

namespace hotel {
struct Hotel;
}

namespace hotel::pets_api {

// What the hotel serves (hotel/pets/api.cpp defines each), on the game thread: the request, and where its
// answer goes (once, now or later).
void empty_inventory(Hotel& h, const ::hotel::api::pets::EmptyInventory& request, api::Answer<::hotel::api::pets::Done> answer);
void show_inventory(Hotel& h, const ::hotel::api::pets::ShowInventory& request, api::Answer<::hotel::api::pets::Done> answer);

// A request to the module, to its handler (hotel/api/api.cpp calls it): BAD_REQUEST for a call it does not know.
void serve(Hotel& h, const api::Reply& reply, const hotel_pets_Request& request);

}  // namespace hotel::pets_api
