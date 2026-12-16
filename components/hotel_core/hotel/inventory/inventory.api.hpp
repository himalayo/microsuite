// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/inventory/inventory.proto: change the .proto, not this.

// The inventory module's API (hotel/inventory, and the client's side of it in hotel/users/furniture.*): a user's furniture.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/api/typed.hpp"
#include "hotel/inventory/inventory.pb.h"

namespace hotel::api::inventory {

struct Done {};

struct Nothing {};

// Every item in the user's inventory gone, for good (Arcturus's QueryDeleteHabboItems). Nothing is sent.
struct EmptyItems {
    int32_t user_id = 0;
};

// The furniture list (InventoryItems) of of_user's items, sent to to_user.
struct ShowItems {
    int32_t to_user = 0;
    int32_t of_user = 0;
};

// The client told to ask for its inventory again (InventoryRefresh).
struct Refresh {
    int32_t user_id = 0;
};

// The items shown as new (UnseenItems, furniture).
struct NotifyNew {
    int32_t user_id = 0;
    std::vector<int32_t> item_ids = {};
};

// The badge, online or not, as Arcturus's addBadge: unless they have it; one online is sent it, shown it as new, and told in a
// bubble (with the text commands.generic.cmd_badge.received).
struct GiveBadge {
    int32_t user_id = 0;
    std::string code = {};
};

struct Given {
    bool given = false;
};

// Each struct to its nanopb form (pointing at it, and at what arena holds: both outlive the encoding), and back.
void to_pb(const Done& m, hotel_inventory_Done& p, Arena& arena);
Done from_pb(const hotel_inventory_Done& p);
void to_pb(const Nothing& m, hotel_inventory_Nothing& p, Arena& arena);
Nothing from_pb(const hotel_inventory_Nothing& p);
void to_pb(const EmptyItems& m, hotel_inventory_EmptyItems& p, Arena& arena);
EmptyItems from_pb(const hotel_inventory_EmptyItems& p);
void to_pb(const ShowItems& m, hotel_inventory_ShowItems& p, Arena& arena);
ShowItems from_pb(const hotel_inventory_ShowItems& p);
void to_pb(const Refresh& m, hotel_inventory_Refresh& p, Arena& arena);
Refresh from_pb(const hotel_inventory_Refresh& p);
void to_pb(const NotifyNew& m, hotel_inventory_NotifyNew& p, Arena& arena);
NotifyNew from_pb(const hotel_inventory_NotifyNew& p);
void to_pb(const GiveBadge& m, hotel_inventory_GiveBadge& p, Arena& arena);
GiveBadge from_pb(const hotel_inventory_GiveBadge& p);
void to_pb(const Given& m, hotel_inventory_Given& p, Arena& arena);
Given from_pb(const hotel_inventory_Given& p);

// The inventory module's calls, each with what it answers (Done: its status alone). Every call of Request, under its name: the typed
// API (hotel/inventory/inventory.api.hpp, hotel/api/client.hpp) is written from it by scripts/gen_protos.sh.
class Api {
public:
    static constexpr uint32_t MODULE = hotel_api_Request_inventory_tag;  // Grants::module<Api>()

    explicit Api(Local& local) : local_(local) {}

    // Each call: false when the hotel would not take it (its queue is full, or the client is disconnected), and then is
    // not called. then gets the answer on the client's thread; none, and the answer is not waited for.

    // Every item in the user's inventory gone, for good (Arcturus's QueryDeleteHabboItems). Nothing is sent.
    bool empty_items(const EmptyItems& request, Then<Done> then = {}) const;
    // The furniture list (InventoryItems) of of_user's items, sent to to_user.
    bool show_items(const ShowItems& request, Then<Done> then = {}) const;
    // The client told to ask for its inventory again (InventoryRefresh).
    bool refresh(const Refresh& request, Then<Done> then = {}) const;
    // The items shown as new (UnseenItems, furniture).
    bool notify_new(const NotifyNew& request, Then<Done> then = {}) const;
    // The badge, online or not, as Arcturus's addBadge: unless they have it; one online is sent it, shown it as new, and told in a
    // bubble (with the text commands.generic.cmd_badge.received).
    bool give_badge(const GiveBadge& request, Then<Given> then = {}) const;

    // From now on, this module's events (those sent to every client that subscribed; some come unasked).
    bool subscribe() const { return local_.subscribe({hotel_api_Event_inventory_tag}); }

    // An event of this module, to its handler (Client calls it).
    void dispatch(const hotel_inventory_Event& event) const;

private:
    Local& local_;
};

}  // namespace hotel::api::inventory

namespace hotel::api {

template <>
struct CallOf<inventory::EmptyItems> {
    static constexpr uint32_t module = hotel_api_Request_inventory_tag;
    static constexpr uint32_t call = hotel_inventory_Request_empty_items_tag;
};
template <>
struct CallOf<inventory::ShowItems> {
    static constexpr uint32_t module = hotel_api_Request_inventory_tag;
    static constexpr uint32_t call = hotel_inventory_Request_show_items_tag;
};
template <>
struct CallOf<inventory::Refresh> {
    static constexpr uint32_t module = hotel_api_Request_inventory_tag;
    static constexpr uint32_t call = hotel_inventory_Request_refresh_tag;
};
template <>
struct CallOf<inventory::NotifyNew> {
    static constexpr uint32_t module = hotel_api_Request_inventory_tag;
    static constexpr uint32_t call = hotel_inventory_Request_notify_new_tag;
};
template <>
struct CallOf<inventory::GiveBadge> {
    static constexpr uint32_t module = hotel_api_Request_inventory_tag;
    static constexpr uint32_t call = hotel_inventory_Request_give_badge_tag;
};

}  // namespace hotel::api

namespace hotel {
struct Hotel;
}

namespace hotel::inventory_api {

// What the hotel serves (hotel/inventory/api.cpp defines each), on the game thread: the request, and where its
// answer goes (once, now or later).
void empty_items(Hotel& h, const ::hotel::api::inventory::EmptyItems& request, api::Answer<::hotel::api::inventory::Done> answer);
void show_items(Hotel& h, const ::hotel::api::inventory::ShowItems& request, api::Answer<::hotel::api::inventory::Done> answer);
void refresh(Hotel& h, const ::hotel::api::inventory::Refresh& request, api::Answer<::hotel::api::inventory::Done> answer);
void notify_new(Hotel& h, const ::hotel::api::inventory::NotifyNew& request, api::Answer<::hotel::api::inventory::Done> answer);
void give_badge(Hotel& h, const ::hotel::api::inventory::GiveBadge& request, api::Answer<::hotel::api::inventory::Given> answer);

// A request to the module, to its handler (hotel/api/api.cpp calls it): BAD_REQUEST for a call it does not know.
void serve(Hotel& h, const api::Reply& reply, const hotel_inventory_Request& request);

}  // namespace hotel::inventory_api
