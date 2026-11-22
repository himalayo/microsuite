// The accounts /api/login accepts: the one from the platform's configuration, and those made with POST /api/register. They live in
// RAM until reboot, like the rest of the hotel. Only a salted PBKDF2 hash of each password is kept.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>

#include "core/config.hpp"
#include "core/crypto.hpp"

namespace core {

// Arcturus's rules for a username (ChangeNameCheckUsernameEvent, with base_database.sql's allowed.username.characters): 3 to 15
// characters, from these. Names are unique ignoring case.
constexpr size_t USERNAME_MIN = 3;
constexpr size_t USERNAME_MAX = 15;
constexpr std::string_view USERNAME_CHARACTERS = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890-=!?@:,.";
constexpr size_t PASSWORD_MIN = 8;
constexpr size_t PASSWORD_MAX = 64;
// PBKDF2 rounds per password hash, one hash per login or registration: about 150 ms on the ESP32, on the hashing thread
// (core/hasher.hpp); under 1 ms on Linux.
constexpr uint32_t PASSWORD_ITERATIONS = 1024;

bool valid_username(std::string_view name);

struct Account {
    bool used = false;
    bool ready = false;  // its hash is made: until then the name is taken, but nobody can log in with it
    char username[USERNAME_MAX + 1] = "";  // as registered; the configured account's too must fit
    std::array<uint8_t, 16> salt{};
    Digest hash{};
};

class AccountStore {
public:
    enum class Added { ok, invalid_username, invalid_password, taken, full, busy };

    // A new account, checked against the rules above, hashed here and now. For tests and start-up.
    Added add(std::string_view username, std::string_view password);
    // The same, with the hash made on the hashing thread. On ok the name is taken at once, and done(account) runs on the game thread
    // once the account can log in; on anything else done is never called. busy: the hashing thread has no room. Game thread.
    Added add_async(std::string_view username, std::string_view password, std::function<void(const Account&)> done);
    // The platform's configured account: any username that fits, any non-empty password.
    Added add_configured(std::string_view username, std::string_view password);

    // The account whose name matches username, ignoring case, if password is its password; nullptr otherwise. It takes the same time
    // whether or not the name exists.
    const Account* check(std::string_view username, std::string_view password) const;
    // The same, with the hash made on the hashing thread: done(account or nullptr) on the game thread. False, without calling done,
    // when the hashing thread has no room. Game thread.
    bool check_async(std::string_view username, std::string_view password, std::function<void(const Account*)> done) const;
    // The account whose name matches username, ignoring case, or nullptr. Checks no password.
    const Account* find(std::string_view username) const;

    size_t count() const;
    void clear();  // for tests

private:
    Added insert(std::string_view username, std::string_view password);
    Account* free_slot();

    std::array<Account, MAX_ACCOUNTS> slots_{};
};

extern AccountStore g_accounts;

}  // namespace core
