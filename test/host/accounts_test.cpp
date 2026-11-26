// host_test: link hotel_core
// Accounts: HMAC and PBKDF2 against their RFCs' vectors, the username and password rules, checking passwords, and doing both on the
// hashing thread; renaming accounts and sessions.
#include "core/accounts.hpp"

#include <chrono>
#include <string>
#include <thread>

#include "core/hasher.hpp"

#include "helpers.hpp"

namespace {

std::string hex(const core::Digest& d) {
    std::string s;
    char b[3];
    for (uint8_t x : d) {
        std::snprintf(b, sizeof b, "%02x", x);
        s += b;
    }
    return s;
}

std::span<const uint8_t> bytes(std::string_view s) { return {reinterpret_cast<const uint8_t*>(s.data()), s.size()}; }

using Added = core::AccountStore::Added;

void hmac_matches_rfc_4231() {
    CHECK(hex(core::hmac_sha256("Jefe", bytes("what do ya want for nothing?"))) ==
          "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    const std::string long_key(131, '\xaa');  // test case 6: a key longer than a block is hashed first
    CHECK(hex(core::hmac_sha256(long_key, bytes("Test Using Larger Than Block-Size Key - Hash Key First"))) ==
          "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
}

void pbkdf2_matches_rfc_7914_vectors() {
    CHECK(hex(core::pbkdf2_sha256("password", bytes("salt"), 1)) ==
          "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
    CHECK(hex(core::pbkdf2_sha256("password", bytes("salt"), 2)) ==
          "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");
    CHECK(hex(core::pbkdf2_sha256("password", bytes("salt"), 4096)) ==
          "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");
}

void username_rules() {
    CHECK(core::valid_username("bob"));
    CHECK(core::valid_username("Abc-=!?@:,.123"));
    CHECK(core::valid_username("fifteen_chars__") == false);  // '_' is not in base_database.sql's list
    CHECK(core::valid_username("fifteencharsxyz"));
    CHECK(!core::valid_username("ab"));
    CHECK(!core::valid_username("sixteencharsxyzw"));
    CHECK(!core::valid_username("with space"));
    CHECK(!core::valid_username("tab\there"));
    CHECK(!core::valid_username(std::string_view("nul\0x", 5)));
    CHECK(!core::valid_username("caf\xc3\xa9"));
}

void add_and_check() {
    core::AccountStore s;
    CHECK(s.add("Alice", "correct horse") == Added::ok);
    const core::Account* a = s.check("Alice", "correct horse");
    CHECK(a && std::string_view(a->username) == "Alice");
    CHECK(s.check("aLiCe", "correct horse") == a);  // a name matches ignoring case, and gives the account's own spelling
    CHECK(s.check("Alice", "Correct horse") == nullptr);
    CHECK(s.check("Alice", "") == nullptr);
    CHECK(s.check("nobody", "correct horse") == nullptr);
    CHECK(s.add("ALICE", "another password") == Added::taken);
    CHECK(s.check("Alice", "another password") == nullptr);  // the taken name kept its password
    CHECK(s.find("ALICE") == a);
    CHECK(s.find("bob") == nullptr);
    CHECK(s.count() == 1);
}

void password_rules() {
    core::AccountStore s;
    CHECK(s.add("bob", "short") == Added::invalid_password);
    CHECK(s.add("bob", std::string(core::PASSWORD_MAX + 1, 'p')) == Added::invalid_password);
    CHECK(s.add("bob", std::string(core::PASSWORD_MIN, 'p')) == Added::ok);
    CHECK(s.add("carol", std::string(core::PASSWORD_MAX, 'p')) == Added::ok);
    CHECK(s.check("carol", std::string(core::PASSWORD_MAX, 'p')));
    CHECK(s.add("x", "long enough") == Added::invalid_username);
    CHECK(s.count() == 2);
}

void same_password_different_hash() {
    core::AccountStore s;
    CHECK(s.add("dave", "same password") == Added::ok);
    CHECK(s.add("erin", "same password") == Added::ok);
    const core::Account* d = s.check("dave", "same password");
    const core::Account* e = s.check("erin", "same password");
    CHECK(d && e && d->salt != e->salt && !core::digest_equal(d->hash, e->hash));
}

void configured_account() {
    core::AccountStore s;
    // The configured account skips the rules a registration must follow, but not uniqueness.
    CHECK(s.add_configured("admin_user", "pw") == Added::ok);
    CHECK(s.check("admin_user", "pw"));
    CHECK(s.add("ADMIN", "long enough") == Added::ok);
    CHECK(s.add_configured("Admin_User", "pw2") == Added::taken);
    CHECK(s.add_configured("", "pw") == Added::invalid_username);
    CHECK(s.add_configured("way_too_long_for_a_name", "pw") == Added::invalid_username);
    CHECK(s.add_configured("someone", "") == Added::invalid_password);
}

void renaming() {
    using Renamed = core::AccountStore::Renamed;
    core::AccountStore s;
    CHECK(s.add("Fay", "fay password") == Added::ok);
    CHECK(s.add("gus", "gus password") == Added::ok);
    CHECK(s.add_configured("root", "pw") == Added::ok);
    CHECK(s.rename("FAY", "Faye") == Renamed::ok);  // found ignoring case, keeping the password
    CHECK(s.check("Faye", "fay password") && !s.find("fay") && std::string_view(s.find("faye")->username) == "Faye");
    CHECK(s.rename("Faye", "GUS") == Renamed::taken);
    CHECK(s.rename("Faye", "no spaces") == Renamed::invalid_username);
    CHECK(s.rename("Faye", "faye") == Renamed::ok && std::string_view(s.find("Faye")->username) == "faye");  // only the case
    CHECK(s.rename("nobody", "somebody") == Renamed::no_account);
    CHECK(s.rename("root", "toor") == Renamed::no_account);  // the configured account is set again at every start
    CHECK(s.add("Faye", "long enough") == Added::taken && s.add("Fay", "long enough") == Added::ok);  // the old name is free
    CHECK(s.count() == 4);

    char token[65];
    core::Session* a = core::g_sessions.create("hal", 60, token);
    core::Session* b = core::g_sessions.create("hal", 60, token);
    core::Session* c = core::g_sessions.create("Hal", 60, token);
    CHECK(a && b && c);
    core::g_sessions.rename_user("hal", "harold");
    if (a && b && c) CHECK(std::string_view(a->user) == "harold" && std::string_view(b->user) == "harold" && std::string_view(c->user) == "Hal");
    for (core::Session* x : {a, b, c})
        if (x) core::g_sessions.end(x->id, "logout");
}

void full_store_refuses() {
    core::AccountStore s;
    for (size_t i = 0; i < core::MAX_ACCOUNTS; i++) CHECK(s.add("user" + std::to_string(i), "long enough") == Added::ok);
    const core::Account* first = s.find("USER0");
    for (size_t i = 0; i < core::MAX_ACCOUNTS; i++) CHECK(s.find("user" + std::to_string(i)) != nullptr);
    CHECK(first && std::string_view(first->username) == "user0" && s.check("user0", "long enough") == first);  // not moved
    CHECK(s.add("onemore", "long enough") == Added::full);
    CHECK(s.add("user0", "long enough") == Added::taken);  // taken is still told apart from full
    CHECK(s.count() == core::MAX_ACCOUNTS);
}

// Runs posted work until pred holds, for up to 5 s of real time: the hashing thread is a real thread.
template <class Pred>
bool wait_for(Pred pred) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!pred()) {
        if (std::chrono::steady_clock::now() > deadline) return false;
        fake::run_posted();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

void add_async_takes_the_name_at_once() {
    CHECK(core::hasher::start());
    core::AccountStore s;
    const core::Account* added = nullptr;
    CHECK(s.add_async("Frank", "long enough", [&](const core::Account& a) { added = &a; }) == Added::ok);
    CHECK(s.add_async("FRANK", "long enough", [](const core::Account&) {}) == Added::taken);  // before the hash is back
    CHECK(s.add("frank", "long enough") == Added::taken);
    CHECK(added == nullptr);  // done runs on the game thread, from posted work
    CHECK(wait_for([&] { return added != nullptr; }));
    CHECK(added && std::string_view(added->username) == "Frank" && added->ready);
    CHECK(s.check("frank", "long enough") == added);
    CHECK(s.add_async("x", "long enough", [](const core::Account&) {}) == Added::invalid_username);
    CHECK(s.add_async("Grace", "short", [](const core::Account&) {}) == Added::invalid_password);
    CHECK(core::hasher::pending() == 0);
}

void not_ready_account_cannot_log_in() {
    core::AccountStore s;
    bool done = false;
    CHECK(s.add_async("Heidi", "long enough", [&](const core::Account&) { done = true; }) == Added::ok);
    CHECK(s.check("Heidi", "long enough") == nullptr);  // the hash is still on its way
    CHECK(wait_for([&] { return done; }));
    CHECK(s.check("Heidi", "long enough") != nullptr);
}

void check_async_answers_on_the_game_thread() {
    core::AccountStore s;
    CHECK(s.add("Ivan", "correct horse") == Added::ok);
    int answers = 0;
    const core::Account* right = nullptr;
    const core::Account* wrong = reinterpret_cast<const core::Account*>(1);
    const core::Account* unknown = reinterpret_cast<const core::Account*>(1);
    CHECK(s.check_async("ivan", "correct horse", [&](const core::Account* a) { right = a, answers++; }));
    CHECK(s.check_async("Ivan", "wrong horse", [&](const core::Account* a) { wrong = a, answers++; }));
    CHECK(s.check_async("nobody", "correct horse", [&](const core::Account* a) { unknown = a, answers++; }));
    CHECK(wait_for([&] { return answers == 3; }));
    CHECK(right && std::string_view(right->username) == "Ivan");
    CHECK(wrong == nullptr);
    CHECK(unknown == nullptr);
}

void hasher_refuses_when_full() {
    core::AccountStore s;
    CHECK(s.add("Judy", "long enough") == Added::ok);
    int answers = 0;
    for (size_t i = 0; i < core::MAX_PENDING_HASHES; i++)
        CHECK(s.check_async("Judy", "long enough", [&](const core::Account*) { answers++; }));
    CHECK(core::hasher::pending() == core::MAX_PENDING_HASHES);
    bool extra_called = false;
    CHECK(!s.check_async("Judy", "long enough", [&](const core::Account*) { extra_called = true; }));
    CHECK(s.add_async("Mallory", "long enough", [](const core::Account&) {}) == Added::busy);
    CHECK(s.find("Mallory") == nullptr && s.count() == 1);  // a refused registration does not keep the name, or a slot
    CHECK(wait_for([&] { return answers == int(core::MAX_PENDING_HASHES); }));
    CHECK(!extra_called);
    CHECK(core::hasher::pending() == 0);
    CHECK(s.add_async("Mallory", "long enough", [&](const core::Account&) { answers++; }) == Added::ok);
    CHECK(wait_for([&] { return answers == int(core::MAX_PENDING_HASHES) + 1; }));
}

}  // namespace

int main() {
    return run_tests({
        {"hmac_matches_rfc_4231", hmac_matches_rfc_4231},
        {"pbkdf2_matches_rfc_7914_vectors", pbkdf2_matches_rfc_7914_vectors},
        {"username_rules", username_rules},
        {"add_and_check", add_and_check},
        {"password_rules", password_rules},
        {"same_password_different_hash", same_password_different_hash},
        {"configured_account", configured_account},
        {"renaming", renaming},
        {"full_store_refuses", full_store_refuses},
        {"add_async_takes_the_name_at_once", add_async_takes_the_name_at_once},
        {"not_ready_account_cannot_log_in", not_ready_account_cannot_log_in},
        {"check_async_answers_on_the_game_thread", check_async_answers_on_the_game_thread},
        {"hasher_refuses_when_full", hasher_refuses_when_full},
    });
}
