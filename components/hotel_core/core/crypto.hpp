#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "platform/platform.hpp"

namespace core {

using Digest = platform::Digest;

inline Digest sha256(std::string_view s) { return platform::sha256(s); }

// Compares every byte, so the time taken does not reveal where two digests differ.
bool digest_equal(const Digest& a, const Digest& b);

// HMAC-SHA256 (RFC 2104), for a message of up to 64 bytes.
Digest hmac_sha256(std::string_view key, std::span<const uint8_t> message);

// PBKDF2-HMAC-SHA256 (RFC 8018), the first 32-byte block: all a password hash needs. salt is at most 60 bytes.
Digest pbkdf2_sha256(std::string_view password, std::span<const uint8_t> salt, uint32_t iterations);

}  // namespace core
