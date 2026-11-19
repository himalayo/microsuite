#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace core {

using Digest = std::array<uint8_t, 32>;

Digest sha256(std::string_view s);

// Compares every byte, so the time taken does not reveal where two digests differ.
bool digest_equal(const Digest& a, const Digest& b);

}  // namespace core
