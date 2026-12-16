// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/common/settings.proto: change the .proto, not this.

// The hotel's settings and texts (hotel/common/settings.hpp): Arcturus's emulator_settings and emulator_texts, in Redis.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/api/typed.hpp"
#include "hotel/common/settings.pb.h"

namespace hotel::api::settings {

struct Done {};

struct Nothing {};

// The values of these keys that the hotel has (UNAVAILABLE when Redis cannot be reached), answered once read.
struct GetSettings {
    std::vector<std::string> keys = {};
};

struct GetTexts {
    std::vector<std::string> keys = {};
};

struct Value {
    std::string key = {};
    std::string value = {};
};

struct Values {
    std::vector<Value> values = {};
};

// Each struct to its nanopb form (pointing at it, and at what arena holds: both outlive the encoding), and back.
void to_pb(const Done& m, hotel_settings_Done& p, Arena& arena);
Done from_pb(const hotel_settings_Done& p);
void to_pb(const Nothing& m, hotel_settings_Nothing& p, Arena& arena);
Nothing from_pb(const hotel_settings_Nothing& p);
void to_pb(const GetSettings& m, hotel_settings_GetSettings& p, Arena& arena);
GetSettings from_pb(const hotel_settings_GetSettings& p);
void to_pb(const GetTexts& m, hotel_settings_GetTexts& p, Arena& arena);
GetTexts from_pb(const hotel_settings_GetTexts& p);
void to_pb(const Value& m, hotel_settings_Value& p, Arena& arena);
Value from_pb(const hotel_settings_Value& p);
void to_pb(const Values& m, hotel_settings_Values& p, Arena& arena);
Values from_pb(const hotel_settings_Values& p);

// The settings module's calls, each with what it answers (Done: its status alone). Every call of Request, under its name: the typed
// API (hotel/common/settings.api.hpp, hotel/api/client.hpp) is written from it by scripts/gen_protos.sh.
class Api {
public:
    static constexpr uint32_t MODULE = hotel_api_Request_settings_tag;  // Grants::module<Api>()

    explicit Api(Local& local) : local_(local) {}

    // Each call: false when the hotel would not take it (its queue is full, or the client is disconnected), and then is
    // not called. then gets the answer on the client's thread; none, and the answer is not waited for.

    // The values of these keys that the hotel has (UNAVAILABLE when Redis cannot be reached), answered once read.
    bool get_settings(const GetSettings& request, Then<Values> then = {}) const;
    bool get_texts(const GetTexts& request, Then<Values> then = {}) const;

    // From now on, this module's events (those sent to every client that subscribed; some come unasked).
    bool subscribe() const { return local_.subscribe({hotel_api_Event_settings_tag}); }

    // An event of this module, to its handler (Client calls it).
    void dispatch(const hotel_settings_Event& event) const;

private:
    Local& local_;
};

}  // namespace hotel::api::settings

namespace hotel::api {

template <>
struct CallOf<settings::GetSettings> {
    static constexpr uint32_t module = hotel_api_Request_settings_tag;
    static constexpr uint32_t call = hotel_settings_Request_get_settings_tag;
};
template <>
struct CallOf<settings::GetTexts> {
    static constexpr uint32_t module = hotel_api_Request_settings_tag;
    static constexpr uint32_t call = hotel_settings_Request_get_texts_tag;
};

}  // namespace hotel::api

namespace hotel {
struct Hotel;
}

namespace hotel::settings_api {

// What the hotel serves (hotel/common/api.cpp defines each), on the game thread: the request, and where its
// answer goes (once, now or later).
void get_settings(Hotel& h, const ::hotel::api::settings::GetSettings& request, api::Answer<::hotel::api::settings::Values> answer);
void get_texts(Hotel& h, const ::hotel::api::settings::GetTexts& request, api::Answer<::hotel::api::settings::Values> answer);

// A request to the module, to its handler (hotel/api/api.cpp calls it): BAD_REQUEST for a call it does not know.
void serve(Hotel& h, const api::Reply& reply, const hotel_settings_Request& request);

}  // namespace hotel::settings_api
