#include <string>
#include <vector>

#include "hotel/common/settings.api.hpp"
#include "hotel/common/settings.hpp"
#include "hotel/hotel.hpp"

namespace hotel::settings_api {

namespace msg = api::settings;

namespace {

// Read from the hash, then answered: the client that asked may have gone by then (the answer then goes nowhere).
void read(Hotel& h, const char* hash, std::vector<std::string> keys, api::Answer<msg::Values> answer) {
    read_hash(h, hash, std::move(keys), [answer](Hotel&, bool ok, const Settings& values) {
        if (!ok) return answer.status(api::Status::UNAVAILABLE);
        msg::Values out;
        for (const auto& [key, value] : values.values()) out.values.push_back({.key = key, .value = value});
        answer(out);
    });
}

}  // namespace

void get_settings(Hotel& h, const msg::GetSettings& r, api::Answer<msg::Values> answer) { read(h, "settings", r.keys, answer); }
void get_texts(Hotel& h, const msg::GetTexts& r, api::Answer<msg::Values> answer) { read(h, "texts", r.keys, answer); }

}  // namespace hotel::settings_api
