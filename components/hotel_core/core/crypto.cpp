#include "core/crypto.hpp"

namespace core {

bool digest_equal(const Digest& a, const Digest& b) {
    uint8_t diff = 0;
    for (size_t i = 0; i < a.size(); i++) diff |= a[i] ^ b[i];
    return diff == 0;
}

}  // namespace core
