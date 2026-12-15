#include "core/address.hpp"

#include <arpa/inet.h>
#include <sys/socket.h>

#include <charconv>
#include <cstring>

namespace core {

namespace {

constexpr uint8_t V4_MAPPED[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

bool in(std::span<const Network> list, const Address& a) {
    for (const Network& n : list) {
        if (contains(n, a)) return true;
    }
    return false;
}

}  // namespace

std::optional<Address> address_from_bytes(std::span<const uint8_t> bytes) {
    Address a;
    if (bytes.size() == 4) {
        std::memcpy(a.bytes.data(), bytes.data(), 4);
        a.v4 = true;
    } else if (bytes.size() == 16) {
        if (std::memcmp(bytes.data(), V4_MAPPED, sizeof V4_MAPPED) == 0) return address_from_bytes(bytes.subspan(12));
        std::memcpy(a.bytes.data(), bytes.data(), 16);
    } else {
        return std::nullopt;
    }
    return a;
}

std::optional<Address> parse_address(std::string_view text) {
    text = trim(text);
    if (!text.empty() && text.front() == '[') {  // [v6] or [v6]:port
        const size_t close = text.find(']');
        if (close == std::string_view::npos) return std::nullopt;
        const std::string_view rest = text.substr(close + 1);
        if (!rest.empty() && rest.front() != ':') return std::nullopt;
        text = text.substr(1, close - 1);
    } else if (const size_t colon = text.find(':'); colon != std::string_view::npos && text.find(':', colon + 1) == std::string_view::npos) {
        text = text.substr(0, colon);  // one colon: IPv4 with a port
    }
    if (text.empty() || text.size() >= INET6_ADDRSTRLEN) return std::nullopt;
    char buf[INET6_ADDRSTRLEN];
    std::memcpy(buf, text.data(), text.size());
    buf[text.size()] = '\0';
    uint8_t bytes[16];
    if (inet_pton(AF_INET, buf, bytes) == 1) return address_from_bytes(std::span(bytes, 4));
    if (inet_pton(AF_INET6, buf, bytes) == 1) return address_from_bytes(std::span(bytes, 16));
    return std::nullopt;
}

std::string to_string(const Address& a) {
    char buf[INET6_ADDRSTRLEN] = "";
    inet_ntop(a.v4 ? AF_INET : AF_INET6, a.bytes.data(), buf, sizeof buf);
    return buf;
}

std::optional<Network> parse_network(std::string_view text) {
    text = trim(text);
    const size_t slash = text.find('/');
    const auto base = parse_address(text.substr(0, slash));
    if (!base) return std::nullopt;
    const int max = base->v4 ? 32 : 128;
    int prefix = max;
    if (slash != std::string_view::npos) {
        const std::string_view bits = text.substr(slash + 1);
        const auto [end, ec] = std::from_chars(bits.data(), bits.data() + bits.size(), prefix);
        if (ec != std::errc() || end != bits.data() + bits.size() || prefix < 0 || prefix > max) return std::nullopt;
    }
    return Network{*base, prefix};
}

bool contains(const Network& n, const Address& a) {
    if (n.base.v4 != a.v4) return false;
    const int whole = n.prefix / 8, bits = n.prefix % 8;
    if (std::memcmp(n.base.bytes.data(), a.bytes.data(), size_t(whole)) != 0) return false;
    if (bits == 0) return true;
    const uint8_t mask = uint8_t(0xff << (8 - bits));
    return (n.base.bytes[size_t(whole)] & mask) == (a.bytes[size_t(whole)] & mask);
}

std::optional<std::vector<Network>> parse_networks(std::string_view list, std::string* bad) {
    std::vector<Network> out;
    while (!list.empty()) {
        const size_t end = list.find_first_of(", \t");
        const std::string_view item = list.substr(0, end);
        list = end == std::string_view::npos ? std::string_view() : list.substr(end + 1);
        if (item.empty()) continue;
        const auto n = parse_network(item);
        if (!n) {
            if (bad) *bad = item;
            return std::nullopt;
        }
        out.push_back(*n);
    }
    return out;
}

Address client_address(const Address& peer, std::string_view forwarded_for, std::span<const Network> trusted) {
    if (!in(trusted, peer)) return peer;
    Address client = peer;  // the nearest hop whose word is believed
    while (!forwarded_for.empty()) {
        const size_t comma = forwarded_for.rfind(',');
        const std::string_view item = comma == std::string_view::npos ? forwarded_for : forwarded_for.substr(comma + 1);
        forwarded_for = comma == std::string_view::npos ? std::string_view() : forwarded_for.substr(0, comma);
        if (trim(item).empty()) continue;
        const auto a = parse_address(item);
        if (!a) return client;  // unreadable: what is left of it cannot be believed either
        client = *a;
        if (!in(trusted, client)) return client;
    }
    return client;
}

}  // namespace core
