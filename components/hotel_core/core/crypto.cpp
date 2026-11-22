#include "core/crypto.hpp"

#include <algorithm>
#include <cstring>

namespace core {

namespace {
constexpr size_t BLOCK = 64;  // SHA-256's block size
}

bool digest_equal(const Digest& a, const Digest& b) {
    uint8_t diff = 0;
    for (size_t i = 0; i < a.size(); i++) diff |= a[i] ^ b[i];
    return diff == 0;
}

Digest hmac_sha256(std::string_view key, std::span<const uint8_t> message) {
    uint8_t k[BLOCK] = {};
    if (key.size() > BLOCK) {
        const Digest d = sha256(key);
        std::memcpy(k, d.data(), d.size());
    } else {
        std::memcpy(k, key.data(), key.size());
    }
    uint8_t buf[BLOCK + BLOCK];
    const size_t n = std::min(message.size(), BLOCK);
    for (size_t i = 0; i < BLOCK; i++) buf[i] = k[i] ^ 0x36;
    std::memcpy(buf + BLOCK, message.data(), n);
    const Digest inner = sha256(std::string_view(reinterpret_cast<const char*>(buf), BLOCK + n));
    for (size_t i = 0; i < BLOCK; i++) buf[i] = k[i] ^ 0x5c;
    std::memcpy(buf + BLOCK, inner.data(), inner.size());
    return sha256(std::string_view(reinterpret_cast<const char*>(buf), BLOCK + inner.size()));
}

Digest pbkdf2_sha256(std::string_view password, std::span<const uint8_t> salt, uint32_t iterations) {
    uint8_t first[BLOCK];
    const size_t n = std::min(salt.size(), BLOCK - 4);
    std::memcpy(first, salt.data(), n);
    const uint8_t index[4] = {0, 0, 0, 1};  // INT(1): the first block
    std::memcpy(first + n, index, 4);
    Digest u = hmac_sha256(password, std::span(first, n + 4));
    Digest out = u;
    for (uint32_t i = 1; i < iterations; i++) {
        u = hmac_sha256(password, u);
        for (size_t j = 0; j < out.size(); j++) out[j] ^= u[j];
    }
    return out;
}

}  // namespace core
