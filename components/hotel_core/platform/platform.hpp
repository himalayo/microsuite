// What hotel_core needs from the system it runs on. hotel_core is plain C++20 and calls only these, the C++ standard library, POSIX
// sockets (for Redis) and cJSON; each platform implements them once:
//   main/esp/platform_esp.cpp     the ESP32: esp_timer, the hardware RNG, mbedTLS, ESP_LOG, esp_http_server, FreeRTOS
//   linux/platform_linux.cpp      Linux: uWebSockets, OpenSSL, std::thread
//   test/host/fake_platform.cpp   the host tests
//
// Threading model: one "game thread" owns all game state (sessions, users, connections). Everything in hotel_core that is not marked
// otherwise must run on it. Other threads (the Redis client, a serial reader, Linux's network threads) hand work to it with post().
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace platform {

// A buffer that owns its bytes, so it can be handed to another thread. malloc'd: C++ exceptions are off on the ESP32, so a failed
// new would abort, where malloc returns nullptr.
struct Bytes {
    struct Free {
        void operator()(uint8_t* p) const { std::free(p); }
    };
    std::unique_ptr<uint8_t[], Free> data;
    size_t size = 0;

    static Bytes allocate(size_t n) { return {std::unique_ptr<uint8_t[], Free>(static_cast<uint8_t*>(std::malloc(n))), n}; }
    std::span<const uint8_t> span() const { return {data.get(), size}; }
};

// ---- time, randomness, hashing, logging (any thread) ----

int64_t now_us();  // microseconds, monotonic; on the ESP32, since boot

void random_bytes(std::span<uint8_t> out);  // cryptographically secure

using Digest = std::array<uint8_t, 32>;
Digest sha256(std::string_view data);

enum class Level { Info, Warn, Error };
void log(Level level, const char* tag, const char* fmt, ...) __attribute__((format(printf, 3, 4)));

// ---- threads (any thread) ----

// Runs fn later on the game thread. False, without running it, when the queue is full.
bool post(std::function<void()> fn);

// Starts a thread that runs fn. stack_bytes matters on the ESP32 and is a minimum elsewhere. False when it could not start.
bool spawn(const char* name, size_t stack_bytes, std::function<void()> fn);

// ---- WebSocket connections (game thread) ----
// A connection is identified by the int the platform gave it when it opened: the socket fd on the ESP32.

// Send one complete binary or text message. False when it failed; the connection should then be closed. A platform that writes on
// another thread (Linux) answers true once the message is on its way there, and closes the connection itself if the write fails.
bool ws_send_binary(int conn, std::span<const uint8_t> bytes);
bool ws_send_text(int conn, std::string_view text);
// Several binary messages to one connection, in order, in as few writes as the platform can: one, on Linux. Takes the messages, so
// they can go to another thread without a copy. False as for ws_send_binary; after a failure, the messages after it are not sent.
bool ws_send_binaries(int conn, std::vector<Bytes> messages);

// Asks for the connection to be closed. The platform reports it closed later, as for a close by the client.
void close_connection(int conn);

// ---- diagnostics (any thread) ----

struct MemoryStats {
    size_t free_bytes;      // the ESP32's free heap; the system's available memory on Linux
    size_t min_free_bytes;  // the lowest free_bytes seen since start
    size_t largest_block;   // the biggest single allocation that would succeed now, or free_bytes where that is unknown
};
MemoryStats memory_stats();

// ---- optional hardware ----

void activity_pulse();  // a packet was sent: the ESP32 blinks its LED; a no-op elsewhere

}  // namespace platform

#define LOGI(tag, ...) ::platform::log(::platform::Level::Info, tag, __VA_ARGS__)
#define LOGW(tag, ...) ::platform::log(::platform::Level::Warn, tag, __VA_ARGS__)
#define LOGE(tag, ...) ::platform::log(::platform::Level::Error, tag, __VA_ARGS__)
