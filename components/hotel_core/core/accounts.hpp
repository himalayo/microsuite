// The accounts /api/login accepts: the one from the platform's configuration, and those made with POST /api/register. They live in
// RAM, like the rest of the hotel, until reboot or, where the platform saves them (hotel/persist), for good. Only a salted PBKDF2
// hash of each password is kept.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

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
    bool ready = false;  // its hash is made: until then the name is taken, but nobody can log in with it
    bool configured = false;  // the platform's configured account, set again at every start: never saved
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

    enum class Renamed { ok, no_account, invalid_username, taken };
    // Moves the ready, not configured account called from (ignoring case) to to, keeping its password: no_account otherwise. to
    // must be a valid username not taken by another account; only its case may differ from from. Saved where accounts are, as any
    // change: the saver watches the hotel's renames (hotel/persist). Game thread.
    Renamed rename(std::string_view from, std::string_view to);

    size_t count() const;
    void clear();  // for tests

    // added(account) is called once an account can log in, for every account but the configured one. One listener; game thread.
    void on_added(std::function<void(const Account&)> added) { added_ = std::move(added); }
    // A saved account (hotel/persist), ready at once; added is not called. taken when the name is, as the configured account's may.
    Added restore(std::string_view username, const std::array<uint8_t, 16>& salt, const Digest& hash);

private:
    Added insert(std::string_view username, std::string_view password, bool configured);
    Account* claim(std::string_view username);  // a new account with a fresh salt, or nullptr when there are MAX_ACCOUNTS
    void tell(const Account& a) {
        if (added_ && !a.configured) added_(a);
    }

    // Grows up to MAX_ACCOUNTS. Accounts are never removed, and a deque never moves what it holds as it grows, so an Account& stays
    // valid: add_async holds one across the hash.
    std::deque<Account> accounts_;
    std::unordered_map<std::string, Account*> by_name_;  // by lowercased username
    std::function<void(const Account&)> added_;
};

extern AccountStore g_accounts;

}  // namespace core
