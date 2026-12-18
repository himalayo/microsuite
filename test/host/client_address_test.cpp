// host_test: link hotel_core and api
// Client addresses (core/address.hpp): reading them, ranges, and X-Forwarded-For believed only from trusted proxies; and the REST
// API's login lockout (api/http.hpp), which is per client address: a failure holds up that client, not everyone; and its limit on
// registrations, per client too.
#include "core/address.hpp"

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "api/http.hpp"
#include "core/accounts.hpp"
#include "core/hasher.hpp"
#include "helpers.hpp"

namespace {

using core::Address;
using core::Network;

std::string text(std::string_view s) {
    const auto a = core::parse_address(s);
    return a ? core::to_string(*a) : "-";
}

void reading_addresses() {
    CHECK(text("203.0.113.5") == "203.0.113.5");
    CHECK(text(" 203.0.113.5 ") == "203.0.113.5");
    CHECK(text("203.0.113.5:4711") == "203.0.113.5");  // a port, as some proxies write it
    CHECK(text("2001:db8::1") == "2001:db8::1");
    CHECK(text("2001:DB8:0:0::1") == "2001:db8::1");
    CHECK(text("[2001:db8::1]") == "2001:db8::1");
    CHECK(text("[2001:db8::1]:4711") == "2001:db8::1");
    CHECK(text("::ffff:203.0.113.5") == "203.0.113.5");  // IPv4 mapped into IPv6 is IPv4
    CHECK(text("::1") == "::1");
    for (const char* bad : {"", "1.2.3", "1.2.3.4.5", "256.1.1.1", "abc", "::g", "[::1", "[::1]x", "1.2.3.4:5:6", "example.com"}) {
        CHECK(!core::parse_address(bad));
    }
    const uint8_t v4[4] = {10, 0, 0, 7};
    CHECK(core::to_string(*core::address_from_bytes(std::span(v4, 4))) == "10.0.0.7");
    const uint8_t mapped[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 10, 0, 0, 7};
    const auto m = core::address_from_bytes(std::span(mapped, 16));
    CHECK(m && m->v4 && core::to_string(*m) == "10.0.0.7");
    const uint8_t odd[5] = {};
    CHECK(!core::address_from_bytes(std::span(odd, 5)));
}

void ranges() {
    const auto in = [](std::string_view net, std::string_view addr) {
        return core::contains(*core::parse_network(net), *core::parse_address(addr));
    };
    CHECK(in("10.0.0.0/8", "10.200.3.4"));
    CHECK(!in("10.0.0.0/8", "11.0.0.1"));
    CHECK(in("192.168.1.0/25", "192.168.1.127") && !in("192.168.1.0/25", "192.168.1.128"));
    CHECK(in("0.0.0.0/0", "8.8.8.8"));
    CHECK(in("127.0.0.1", "127.0.0.1") && !in("127.0.0.1", "127.0.0.2"));
    CHECK(in("fd00::/8", "fd12:3456::1") && !in("fd00::/8", "fe80::1"));
    CHECK(in("::1", "::1"));
    CHECK(!in("::/0", "1.2.3.4"));  // IPv6 ranges hold no IPv4 addresses
    CHECK(!in("0.0.0.0/0", "::1"));
    for (const char* bad : {"10.0.0.0/33", "::/129", "10.0.0.0/", "10.0.0.0/x", "/8", "10.0.0.0/-1"}) CHECK(!core::parse_network(bad));
    std::string which;
    const auto list = core::parse_networks("127.0.0.1, 10.0.0.0/8 ::1,,", &which);
    CHECK(list && list->size() == 3);
    CHECK(core::parse_networks("") && core::parse_networks("")->empty());
    CHECK(!core::parse_networks("127.0.0.1, nonsense, ::1", &which) && which == "nonsense");
}

void forwarded_only_from_trusted_proxies() {
    const auto trusted = *core::parse_networks("127.0.0.1, 10.0.0.0/8");
    const auto client = [&](std::string_view peer, std::string_view xff) {
        return core::to_string(core::client_address(*core::parse_address(peer), xff, trusted));
    };
    CHECK(client("198.51.100.7", "1.2.3.4") == "198.51.100.7");               // not a proxy: its header is ignored
    CHECK(client("127.0.0.1", "203.0.113.9") == "203.0.113.9");               // one proxy
    CHECK(client("127.0.0.1", "203.0.113.9, 10.0.0.2") == "203.0.113.9");     // two proxies of ours
    CHECK(client("127.0.0.1", "6.6.6.6, 203.0.113.9") == "203.0.113.9");      // what the client wrote itself is left of it
    CHECK(client("127.0.0.1", "") == "127.0.0.1");                            // no header: the proxy itself
    CHECK(client("127.0.0.1", "10.0.0.3, 10.0.0.2") == "10.0.0.3");           // every hop trusted: the leftmost
    CHECK(client("127.0.0.1", "203.0.113.9, garbage") == "127.0.0.1");        // unreadable: the hop that wrote it
    CHECK(client("127.0.0.1", "203.0.113.9, garbage, 10.0.0.2") == "10.0.0.2");
    CHECK(client("127.0.0.1", " [2001:db8::5]:443 ") == "2001:db8::5");
    CHECK(core::to_string(core::client_address(*core::parse_address("127.0.0.1"), "203.0.113.9", {})) == "127.0.0.1");  // none trusted
}

// ---- the login lockout ----

constexpr const char* USER = "admin";
constexpr const char* PASSWORD = "the right password";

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

struct Answer {
    int status = 0;
    std::string retry_after;
};

Answer log_in(std::string_view client, const char* password) {
    const std::string body = std::string(R"({"username":")") + USER + R"(","password":")" + password + R"(","ttl_s":5})";
    std::optional<api::Response> got;
    api::handle({"POST", "/api/login", "", body.size(), body, client}, [&](api::Response r) { got = std::move(r); });
    CHECK(wait_for([&] { return got.has_value(); }));
    Answer a{got ? got->status : 0, ""};
    if (got) {
        for (const auto& [name, value] : got->headers) {
            if (name == "Retry-After") a.retry_after = value;
        }
    }
    return a;
}

void a_failure_holds_up_only_its_client() {
    api::start({USER, PASSWORD});
    CHECK(log_in("203.0.113.1", "wrong password").status == 401);
    const Answer locked = log_in("203.0.113.1", PASSWORD);
    CHECK(locked.status == 429 && locked.retry_after == "2");  // locked for 1 s
    CHECK(log_in("203.0.113.2", PASSWORD).status == 200);      // anyone else logs in
    CHECK(log_in("2001:db8::1", PASSWORD).status == 200);
    fake::now_us += 1'500'000;
    CHECK(log_in("203.0.113.1", PASSWORD).status == 200);  // the lock is over, and the count starts again
    CHECK(log_in("203.0.113.1", "wrong password").status == 401);
    CHECK(log_in("203.0.113.1", PASSWORD).retry_after == "2");
}

void failures_in_a_row_lock_longer_and_are_forgotten() {
    const char* c = "198.51.100.1";
    CHECK(log_in(c, "wrong password").status == 401);
    fake::now_us += 1'500'000;
    CHECK(log_in(c, "wrong password").status == 401);
    CHECK(log_in(c, PASSWORD).retry_after == "3");  // the second in a row: 2 s
    fake::now_us += 3'000'000;
    CHECK(log_in(c, "wrong password").status == 401);
    CHECK(log_in(c, PASSWORD).retry_after == "5");  // the third: 4 s
    fake::now_us += 16LL * 60 * 1'000'000;          // 15 minutes without a failure
    CHECK(log_in(c, "wrong password").status == 401);
    CHECK(log_in(c, PASSWORD).retry_after == "2");  // counted from one again
}

void more_clients_than_are_counted() {
    fake::now_us += 16LL * 60 * 1'000'000;
    for (size_t i = 0; i <= core::MAX_LOCKOUTS; i++) {
        const std::string c = "192.0.2." + std::to_string(i + 1);
        CHECK(log_in(c, "wrong password").status == 401);
        CHECK(log_in(c, PASSWORD).status == 429);  // the newest is always counted
        fake::now_us += 1000;
    }
    CHECK(log_in("192.0.2.1", PASSWORD).status == 200);  // the first, free soonest, made room
    CHECK(log_in("192.0.2.2", PASSWORD).status == 429);
}

void unknown_clients_share_one_count() {
    fake::now_us += 16LL * 60 * 1'000'000;
    CHECK(log_in("", "wrong password").status == 401);
    CHECK(log_in("", PASSWORD).status == 429);
    CHECK(log_in("203.0.113.50", PASSWORD).status == 200);
}

// A host is given a /64: its other addresses are the same client, its neighbour's /64 another.
void ipv6_is_counted_by_its_64() {
    fake::now_us += 16LL * 60 * 1'000'000;
    CHECK(log_in("2001:db8:1:2::1", "wrong password").status == 401);
    CHECK(log_in("2001:db8:1:2::ffff", PASSWORD).status == 429);
    CHECK(log_in("2001:db8:1:2:abcd:1234:5678:9", PASSWORD).status == 429);
    CHECK(log_in("2001:db8:1:3::1", PASSWORD).status == 200);
    CHECK(log_in("203.0.113.60", PASSWORD).status == 200);
}

// One login waiting per client: a second from it, while the first is being hashed, is told to try again; anyone else's waits its
// turn.
void one_waiting_login_each() {
    fake::now_us += 16LL * 60 * 1'000'000;
    const std::string body = std::string(R"({"username":")") + USER + R"(","password":"wrong password","ttl_s":5})";
    std::vector<int> got;
    const auto send = [&](std::string_view client) {
        api::handle({"POST", "/api/login", "", body.size(), body, client}, [&](api::Response r) { got.push_back(r.status); });
    };
    send("198.51.100.77");
    send("198.51.100.77");
    send("198.51.100.78");
    CHECK(wait_for([&] { return got.size() == 3; }));
    CHECK(got == (std::vector<int>{503, 401, 401}));  // the second at once; then the first, then the other client's
}

// Three registrations an hour per client (its /64 for IPv6): the fourth is refused before its name is taken; others are not held up.
void registrations_per_client() {
    const auto reg = [](std::string_view name, std::string_view client) {
        const std::string body = std::string(R"({"username":")") + std::string(name) + R"(","password":"long enough"})";
        int status = 0;
        api::handle({"POST", "/api/register", "", body.size(), body, client}, [&](api::Response r) { status = r.status; });
        wait_for([&] { return status != 0; });
        return status;
    };
    CHECK(reg("Reg-One", "2001:db8:7::1") == 201);
    CHECK(reg("Reg-Two", "2001:db8:7::2") == 201);
    CHECK(reg("Reg-Two", "2001:db8:7::2") == 409);  // refused names do not count
    CHECK(reg("Reg-Three", "2001:db8:7::3") == 201);
    CHECK(reg("Reg-Four", "2001:db8:7:0:ffff::4") == 429);
    CHECK(!core::g_accounts.find("Reg-Four"));
    CHECK(reg("Reg-Five", "2001:db8:8::1") == 201);  // another /64
    fake::now_us += 3601LL * 1'000'000;
    CHECK(reg("Reg-Four", "2001:db8:7::4") == 201);  // an hour on
}

}  // namespace

int main() {
    return run_tests({
        {"reading_addresses", reading_addresses},
        {"ranges", ranges},
        {"forwarded_only_from_trusted_proxies", forwarded_only_from_trusted_proxies},
        {"a_failure_holds_up_only_its_client", a_failure_holds_up_only_its_client},
        {"failures_in_a_row_lock_longer_and_are_forgotten", failures_in_a_row_lock_longer_and_are_forgotten},
        {"more_clients_than_are_counted", more_clients_than_are_counted},
        {"unknown_clients_share_one_count", unknown_clients_share_one_count},
        {"ipv6_is_counted_by_its_64", ipv6_is_counted_by_its_64},
        {"one_waiting_login_each", one_waiting_login_each},
        {"registrations_per_client", registrations_per_client},
    });
}
