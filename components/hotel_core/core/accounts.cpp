#include "core/accounts.hpp"

#include <cstring>

#include "core/hasher.hpp"
#include "platform/platform.hpp"

namespace core {

namespace {

char lower(char ch) { return ch >= 'A' && ch <= 'Z' ? char(ch - 'A' + 'a') : ch; }

bool same_name(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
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
    return insert(username, password);
}

AccountStore::Added AccountStore::add_configured(std::string_view username, std::string_view password) {
    if (username.empty() || username.size() > USERNAME_MAX) return Added::invalid_username;
    if (password.empty()) return Added::invalid_password;
    return insert(username, password);
}

Account* AccountStore::free_slot() {
    for (Account& a : slots_)
        if (!a.used) return &a;
    return nullptr;
}

namespace {
void claim(Account& a, std::string_view username) {
    a = Account{};
    a.used = true;
    std::memcpy(a.username, username.data(), username.size());
    a.username[username.size()] = '\0';
    platform::random_bytes(a.salt);
}
}  // namespace

AccountStore::Added AccountStore::insert(std::string_view username, std::string_view password) {
    if (find(username)) return Added::taken;
    Account* a = free_slot();
    if (!a) return Added::full;
    claim(*a, username);
    a->hash = pbkdf2_sha256(password, a->salt, PASSWORD_ITERATIONS);
    a->ready = true;
    return Added::ok;
}

AccountStore::Added AccountStore::add_async(std::string_view username, std::string_view password,
                                            std::function<void(const Account&)> done) {
    if (!valid_username(username)) return Added::invalid_username;
    if (password.size() < PASSWORD_MIN || password.size() > PASSWORD_MAX) return Added::invalid_password;
    if (find(username)) return Added::taken;
    Account* a = free_slot();
    if (!a) return Added::full;
    hasher::Salt salt;
    platform::random_bytes(salt);
    // Accounts are never removed, so a stays this account until the hash comes back.
    if (!hasher::hash(std::string(password), salt, [a, done = std::move(done)](const Digest& h) {
            a->hash = h;
            a->ready = true;
            done(*a);
        }))
        return Added::busy;
    claim(*a, username);
    a->salt = salt;
    return Added::ok;
}

const Account* AccountStore::find(std::string_view username) const {
    for (const Account& a : slots_)
        if (a.used && same_name(a.username, username)) return &a;
    return nullptr;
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

size_t AccountStore::count() const {
    size_t n = 0;
    for (const Account& a : slots_) n += a.used;
    return n;
}

void AccountStore::clear() { slots_ = {}; }

}  // namespace core
