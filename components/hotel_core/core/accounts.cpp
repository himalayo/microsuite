#include "core/accounts.hpp"

#include <cstring>

#include "core/hasher.hpp"
#include "platform/platform.hpp"

namespace core {

namespace {

char lower(char ch) { return ch >= 'A' && ch <= 'Z' ? char(ch - 'A' + 'a') : ch; }

std::string lowered(std::string_view name) {
    std::string s(name);
    for (char& ch : s) ch = lower(ch);
    return s;
}

}  // namespace

AccountStore g_accounts;

bool valid_username(std::string_view name) {
    if (name.size() < USERNAME_MIN || name.size() > USERNAME_MAX) return false;
    for (char ch : name)
        if (USERNAME_CHARACTERS.find(ch) == std::string_view::npos) return false;
    return true;
}

AccountStore::Added AccountStore::add(std::string_view username, std::string_view password) {
    if (!valid_username(username)) return Added::invalid_username;
    if (password.size() < PASSWORD_MIN || password.size() > PASSWORD_MAX) return Added::invalid_password;
    return insert(username, password, false);
}

AccountStore::Added AccountStore::add_configured(std::string_view username, std::string_view password) {
    if (username.empty() || username.size() > USERNAME_MAX) return Added::invalid_username;
    if (password.empty()) return Added::invalid_password;
    return insert(username, password, true);
}

Account* AccountStore::claim(std::string_view username) {
    if (accounts_.size() >= MAX_ACCOUNTS) return nullptr;
    Account& a = accounts_.emplace_back();
    std::memcpy(a.username, username.data(), username.size());
    a.username[username.size()] = '\0';
    platform::random_bytes(a.salt);
    by_name_.emplace(lowered(username), &a);
    return &a;
}

AccountStore::Added AccountStore::insert(std::string_view username, std::string_view password, bool configured) {
    if (find(username)) return Added::taken;
    Account* a = claim(username);
    if (!a) return Added::full;
    a->hash = pbkdf2_sha256(password, a->salt, PASSWORD_ITERATIONS);
    a->ready = true;
    a->configured = configured;
    tell(*a);
    return Added::ok;
}

AccountStore::Renamed AccountStore::rename(std::string_view from, std::string_view to) {
    const auto it = by_name_.find(lowered(from));
    if (it == by_name_.end() || !it->second->ready || it->second->configured) return Renamed::no_account;
    if (!valid_username(to)) return Renamed::invalid_username;
    const std::string key = lowered(to);
    if (key != it->first && by_name_.contains(key)) return Renamed::taken;
    Account* a = it->second;
    by_name_.erase(it);
    std::memcpy(a->username, to.data(), to.size());
    a->username[to.size()] = '\0';
    by_name_.emplace(key, a);
    return Renamed::ok;
}

AccountStore::Added AccountStore::restore(std::string_view username, const std::array<uint8_t, 16>& salt, const Digest& hash) {
    if (username.empty() || username.size() > USERNAME_MAX) return Added::invalid_username;
    if (find(username)) return Added::taken;
    Account* a = claim(username);
    if (!a) return Added::full;
    a->salt = salt;
    a->hash = hash;
    a->ready = true;
    return Added::ok;
}

AccountStore::Added AccountStore::add_async(std::string_view username, std::string_view password,
                                            std::function<void(const Account&)> done) {
    if (!valid_username(username)) return Added::invalid_username;
    if (password.size() < PASSWORD_MIN || password.size() > PASSWORD_MAX) return Added::invalid_password;
    if (find(username)) return Added::taken;
    Account* a = claim(username);
    if (!a) return Added::full;
    // Accounts are never removed or moved, so a stays this account until the hash comes back.
    if (!hasher::hash(std::string(password), a->salt, [this, a, done = std::move(done)](const Digest& h) {
            a->hash = h;
            a->ready = true;
            tell(*a);
            done(*a);
        })) {
        // The hashing thread is busy: the account is taken back, as if never added. It is the newest, so nothing else moves.
        by_name_.erase(lowered(username));
        accounts_.pop_back();
        return Added::busy;
    }
    return Added::ok;
}

const Account* AccountStore::find(std::string_view username) const {
    const auto it = by_name_.find(lowered(username));
    return it == by_name_.end() ? nullptr : it->second;
}

namespace {
// An unknown name costs the same hash, against a salt of zeros, so the time does not tell whether the account exists.
constexpr std::array<uint8_t, 16> NO_SALT{};
}  // namespace

const Account* AccountStore::check(std::string_view username, std::string_view password) const {
    const Account* a = find(username);
    const Digest h = pbkdf2_sha256(password, a ? a->salt : NO_SALT, PASSWORD_ITERATIONS);
    return a && a->ready && digest_equal(h, a->hash) ? a : nullptr;
}

bool AccountStore::check_async(std::string_view username, std::string_view password,
                               std::function<void(const Account*)> done) const {
    const Account* a = find(username);
    return hasher::hash(std::string(password), a ? a->salt : NO_SALT, [a, done = std::move(done)](const Digest& h) {
        done(a && a->ready && digest_equal(h, a->hash) ? a : nullptr);
    });
}

size_t AccountStore::count() const { return accounts_.size(); }

void AccountStore::clear() {
    by_name_.clear();
    accounts_.clear();
}

}  // namespace core
