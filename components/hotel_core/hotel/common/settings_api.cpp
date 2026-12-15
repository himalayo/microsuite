#include <string>
#include <vector>

#include "hotel/api/services.hpp"
#include "hotel/common/settings.hpp"
#include "hotel/hotel.hpp"

namespace hotel::settings_api {

namespace {

// Read from the hash, then answered: the client that asked may have gone by then (the reply then goes nowhere).
void read(Hotel& h, const api::Reply& reply, const char* hash, char* const* keys, pb_size_t n) {
    std::vector<std::string> wanted;
    for (pb_size_t i = 0; i < n; i++) wanted.emplace_back(keys[i] ? keys[i] : "");
    read_hash(h, hash, std::move(wanted), [reply](Hotel&, bool ok, const Settings& values) {
        if (!ok) return reply.status(hotel_api_Status_UNAVAILABLE);
        std::vector<hotel_settings_Value> out;
        for (const auto& [key, value] : values.values())
            out.push_back({.key = const_cast<char*>(key.c_str()), .value = const_cast<char*>(value.c_str())});
        hotel_api_Answer a = hotel_api_Answer_init_zero;
        a.which_module = hotel_api_Answer_settings_tag;
        a.module.settings.which_result = hotel_settings_Answer_values_tag;
        a.module.settings.result.values = {.values_count = pb_size_t(out.size()), .values = out.data()};
        reply(a);
    });
}

}  // namespace

void serve(Hotel& h, const api::Reply& reply, const hotel_settings_Request& request) {
    const auto& c = request.call;
    switch (request.which_call) {
        case hotel_settings_Request_get_settings_tag:
            return read(h, reply, "settings", c.get_settings.keys, c.get_settings.keys_count);
        case hotel_settings_Request_get_texts_tag: return read(h, reply, "texts", c.get_texts.keys, c.get_texts.keys_count);
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

}  // namespace hotel::settings_api
