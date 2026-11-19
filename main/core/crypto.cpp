#include "core/crypto.hpp"

#include "mbedtls/sha256.h"

namespace core {

Digest sha256(std::string_view s) {
    Digest d;
    mbedtls_sha256(reinterpret_cast<const unsigned char*>(s.data()), s.size(), d.data(), 0);
    return d;
}

bool digest_equal(const Digest& a, const Digest& b) {
    uint8_t diff = 0;
    for (size_t i = 0; i < a.size(); i++) diff |= a[i] ^ b[i];
    return diff == 0;
}

}  // namespace core
