// Arcturus's settings (its emulator_settings, Emulator.getConfig()) and texts (emulator_texts, Emulator.getTexts()), as
// scripts/load_settings.py puts them in Redis's settings and texts hashes. Read when a packet needs them, a few keys at a time, never
// kept: the board has no room to hold them all. Every read names the value the base data has as its fallback, so a hotel whose
// settings were never loaded, or whose Redis is away, behaves as the base data does.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hotel {

struct Hotel;
struct User;

// The values of the keys asked for that the hash has.
class Settings {
public:
    Settings() = default;
    explicit Settings(std::vector<std::pair<std::string, std::string>> values) : values_(std::move(values)) {}

    std::string_view str(std::string_view key, std::string_view fallback) const;
    // Java's getInt: the fallback for a value that is not a whole number.
    int32_t i32(std::string_view key, int32_t fallback) const;
    // Java's getBoolean: "1" or "true" (any case) is true, anything else false.
    bool boolean(std::string_view key, bool fallback) const;
    double number(std::string_view key, double fallback) const;
    const std::vector<std::pair<std::string, std::string>>& values() const { return values_; }

private:
    const std::string* find(std::string_view key) const;
    std::vector<std::pair<std::string, std::string>> values_;
};

using SettingsReply = std::function<void(Hotel& h, User& user, const Settings& settings)>;

// Reads the keys for the user (query_for): done runs on the game thread, with what Redis has of them, or none of them when Redis
// cannot be reached; it does not run when the user is gone by then.
void with_settings(Hotel& h, User& user, std::vector<std::string> keys, SettingsReply done);
// The same, of the texts.
void with_texts(Hotel& h, User& user, std::vector<std::string> keys, SettingsReply done);

// The keys of a hash ("settings", "texts"), for no user in particular: done runs on the game thread, ok false when Redis could not
// be asked or did not answer.
using HashReply = std::function<void(Hotel& h, bool ok, const Settings& values)>;
void read_hash(Hotel& h, const char* hash, std::vector<std::string> keys, HashReply done);

}  // namespace hotel
