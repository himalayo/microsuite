// Client addresses: where a request came from, for what is limited per client (api/http.hpp's login lockout). The platform knows
// the peer, the other end of the connection; behind a reverse proxy (nginx, Caddy, Cloudflare...) that is the proxy, and the
// client is in the X-Forwarded-For header the proxy added. That header is only believed from a proxy the operator listed as
// trusted: anyone else can write whatever they like in it.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace core {

struct Address {
    std::array<uint8_t, 16> bytes{};  // IPv4 in the first 4
    bool v4 = false;

    bool operator==(const Address&) const = default;
};

// "203.0.113.5", "2001:db8::1", "[2001:db8::1]", an IPv4 address with a port ("203.0.113.5:4711", as some proxies write it) or an
// IPv6 one in brackets with a port ("[2001:db8::1]:4711"). An IPv4 address mapped into IPv6 (::ffff:203.0.113.5) is that IPv4
// address, as a dual-stack socket reports one.
std::optional<Address> parse_address(std::string_view text);
// The raw bytes of a socket address: 4 (IPv4) or 16 (IPv6, a mapped IPv4 one made IPv4). Nothing for any other size.
std::optional<Address> address_from_bytes(std::span<const uint8_t> bytes);
std::string to_string(const Address& a);  // "203.0.113.5", "2001:db8::1"

// An address range: "10.0.0.0/8", "fd00::/8", or one address ("127.0.0.1", "::1").
struct Network {
    Address base;
    int prefix = 0;  // bits that must match: up to 32 for IPv4, 128 for IPv6
};
std::optional<Network> parse_network(std::string_view text);
bool contains(const Network& n, const Address& a);
// A list of ranges separated by commas or spaces. Nothing, naming the first that is not one in bad, if any is not.
std::optional<std::vector<Network>> parse_networks(std::string_view list, std::string* bad = nullptr);

// The client a request came from. peer, unless peer is in trusted: then X-Forwarded-For (forwarded_for, its comma-separated
// addresses, each proxy appending the one it heard from) is read from the right, and the first address not in trusted is the client.
// If every one is trusted, the leftmost is; if one cannot be read, the hop that wrote it (the one to its right) is taken as the
// client, since what is left of it cannot be believed.
Address client_address(const Address& peer, std::string_view forwarded_for, std::span<const Network> trusted);

}  // namespace core
