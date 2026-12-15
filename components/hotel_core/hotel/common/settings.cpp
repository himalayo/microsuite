#include "hotel/common/settings.hpp"

#include <charconv>
#include <cstdlib>
#include <system_error>

#include "core/redis.hpp"
#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"

namespace hotel {

const std::string* Settings::find(std::string_view key) const {
    for (const auto& [k, v] : values_)
        if (k == key) return &v;
    return nullptr;
}

std::string_view Settings::str(std::string_view key, std::string_view fallback) const {
    const std::string* v = find(key);
    return v ? std::string_view{*v} : fallback;
}

int32_t Settings::i32(std::string_view key, int32_t fallback) const {
    const std::string* v = find(key);
    if (!v) return fallback;
    int32_t n = 0;
    const auto [end, ec] = std::from_chars(v->data(), v->data() + v->size(), n);
    return ec == std::errc{} && end == v->data() + v->size() ? n : fallback;
}

bool Settings::boolean(std::string_view key, bool fallback) const {
    const std::string* v = find(key);
    return v ? *v == "1" || text::iequals(*v, "true") : fallback;
}

double Settings::number(std::string_view key, double fallback) const {
    const std::string* v = find(key);
    if (!v || v->empty()) return fallback;
    char* end = nullptr;
    const double d = std::strtod(v->c_str(), &end);
    return end == v->c_str() + v->size() ? d : fallback;
}

namespace {

void with_hash(Hotel& h, User& user, const char* hash, std::vector<std::string> keys, SettingsReply done) {
    std::vector<std::string> command{"HMGET", hash};
    command.insert(command.end(), keys.begin(), keys.end());
    auto reply = [keys, done](Hotel& h, User& u, core::redis::Result& res) {
        std::vector<std::pair<std::string, std::string>> values;
        if (res.ok && res.replies.size() == 1)
            for (size_t i = 0; i < keys.size() && i < res.replies[0].items.size(); i++)
                if (res.replies[0].items[i].is_bulk()) values.emplace_back(keys[i], std::move(res.replies[0].items[i].str));
        done(h, u, Settings{std::move(values)});
    };
    if (!query_for(h, user, {core::redis::Command(command.begin(), command.end())}, reply)) done(h, user, Settings{});
}

}  // namespace

void with_settings(Hotel& h, User& user, std::vector<std::string> keys, SettingsReply done) {
    with_hash(h, user, "settings", std::move(keys), std::move(done));
}

void with_texts(Hotel& h, User& user, std::vector<std::string> keys, SettingsReply done) {
    with_hash(h, user, "texts", std::move(keys), std::move(done));
}

void read_hash(Hotel& h, const char* hash, std::vector<std::string> keys, HashReply done) {
    std::vector<std::string> command{"HMGET", hash};
    command.insert(command.end(), keys.begin(), keys.end());
    auto reply = [&h, keys, done](core::redis::Result& res) {
        if (!res.ok || res.replies.size() != 1) return done(h, false, Settings{});
        std::vector<std::pair<std::string, std::string>> values;
        for (size_t i = 0; i < keys.size() && i < res.replies[0].items.size(); i++)
            if (res.replies[0].items[i].is_bulk()) values.emplace_back(keys[i], std::move(res.replies[0].items[i].str));
        done(h, true, Settings{std::move(values)});
    };
    if (!core::redis::query({core::redis::Command(command.begin(), command.end())}, reply)) done(h, false, Settings{});
}

}  // namespace hotel
