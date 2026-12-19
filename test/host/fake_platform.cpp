#include "fake_platform.hpp"

#include <malloc.h>
#include <openssl/sha.h>

#include <cstdarg>
#include <cstdlib>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>

#include "platform/platform.hpp"

namespace fake {
int64_t now_us = 0;
int64_t wall_offset_us = DEFAULT_WALL_OFFSET_US;
std::vector<Sent> sent;
std::vector<int> closed;
bool send_fails = false;

// Not static: platform::post below adds to them. post may be called from other threads (the hashing thread).
std::mutex g_posted_mutex;
std::deque<std::function<void()>> g_posted;

int run_posted() {
    int n = 0;
    for (;;) {
        std::function<void()> fn;
        {
            std::lock_guard lock(g_posted_mutex);
            if (g_posted.empty()) return n;
            fn = std::move(g_posted.front());
            g_posted.pop_front();
        }
        fn();
        n++;
    }
}

void reset() {
    now_us = 0;
    wall_offset_us = DEFAULT_WALL_OFFSET_US;
    sent.clear();
    closed.clear();
    send_fails = false;
    std::lock_guard lock(g_posted_mutex);
    g_posted.clear();
}
}  // namespace fake

namespace platform {

int64_t now_us() { return fake::now_us; }

int64_t wall_us() { return fake::now_us + fake::wall_offset_us; }

void random_bytes(std::span<uint8_t> out) {
    static uint8_t next = 0;
    for (uint8_t& b : out) b = next++;  // predictable: tests do not need real randomness
}

Digest sha256(std::string_view data) {
    Digest d;
    SHA256(reinterpret_cast<const unsigned char*>(data.data()), data.size(), d.data());
    return d;
}

void log(Level, const char* tag, const char* fmt, ...) {
    if (!std::getenv("HOST_TEST_LOG")) return;
    va_list args;
    va_start(args, fmt);
    std::fprintf(stderr, "  [%s] ", tag);
    std::vfprintf(stderr, fmt, args);
    std::fputc('\n', stderr);
    va_end(args);
}

bool post(std::function<void()> fn) {
    std::lock_guard lock(fake::g_posted_mutex);
    fake::g_posted.push_back(std::move(fn));
    return true;
}

bool spawn(const char*, size_t, std::function<void()> fn) {
    std::thread(std::move(fn)).detach();
    return true;
}

bool ws_send_binary(int conn, std::span<const uint8_t> bytes) {
    if (fake::send_fails) return false;
    fake::sent.push_back({conn, {bytes.begin(), bytes.end()}, false});
    return true;
}

bool ws_send_binaries(int conn, core::PacketList messages) {
    for (const core::Packet& m : messages)
        if (!ws_send_binary(conn, m.span())) return false;
    return true;
}

bool ws_send_text(int conn, std::string_view text) {
    if (fake::send_fails) return false;
    fake::sent.push_back({conn, {text.begin(), text.end()}, true});
    return true;
}

MemoryStats memory_stats() { return {1000, 900, 800}; }

size_t allocated_size(void* block) { return block ? malloc_usable_size(block) : 0; }

bool heap_probing() { return false; }
void heap_probe(std::string_view, int32_t) {}

void close_connection(int conn) { fake::closed.push_back(conn); }

void activity_pulse() {}

}  // namespace platform
