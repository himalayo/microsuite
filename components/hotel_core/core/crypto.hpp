#pragma once

#include <string_view>

#include "platform/platform.hpp"

namespace core {

using Digest = platform::Digest;

inline Digest sha256(std::string_view s) { return platform::sha256(s); }

// Compares every byte, so the time taken does not reveal where two digests differ.
bool digest_equal(const Digest& a, const Digest& b);

}  // namespace core
