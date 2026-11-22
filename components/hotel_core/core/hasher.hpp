// Password hashing off the game thread. PBKDF2 takes about 150 ms on the ESP32, which would hold up everything else there (the room
// ticks, every connection); so a thread of its own, started once, runs the hashes one at a time and posts each result back to the
// game thread.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "core/crypto.hpp"

namespace core::hasher {

using Salt = std::array<uint8_t, 16>;
using Done = std::function<void(const Digest&)>;

// Starts the thread. False when it could not; hash() then refuses everything.
bool start();

// Hashes password with salt (core::PASSWORD_ITERATIONS rounds of PBKDF2) on the hashing thread; done then runs on the game thread
// with the digest, always, however long it has to wait for room in the game thread's queue. False, without calling done, when
// MAX_PENDING_HASHES hashes are already waiting or the thread is not running. Game thread.
bool hash(std::string password, const Salt& salt, Done done);

// Hashes queued or running, whose done has not run yet. Game thread.
size_t pending();

}  // namespace core::hasher
