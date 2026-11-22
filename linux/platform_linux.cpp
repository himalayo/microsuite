// hotel_core's platform interface on Linux. The game thread is the main thread, which runs uWebSockets' event loop; other threads
// hand it work with Loop::defer.
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <sys/sysinfo.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>

#include "platform/platform.hpp"
#include "server.hpp"

namespace server {

namespace {
uWS::Loop* g_loop = nullptr;
std::unordered_map<int, Socket*> g_sockets;
int g_next_id = 1;
const auto g_start = std::chrono::steady_clock::now();
}  // namespace

void init_platform() { g_loop = uWS::Loop::get(); }

int add_socket(Socket* s) {
    const int id = g_next_id++;
    s->getUserData()->id = id;
    g_sockets[id] = s;
    return id;
}

void remove_socket(int id) { g_sockets.erase(id); }

Socket* find_socket(int id) {
    auto it = g_sockets.find(id);
    return it == g_sockets.end() ? nullptr : it->second;
}

}  // namespace server

namespace platform {

int64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - server::g_start).count();
}

void random_bytes(std::span<uint8_t> out) {
    if (RAND_bytes(out.data(), static_cast<int>(out.size())) != 1) {
        std::fputs("RAND_bytes failed\n", stderr);
        std::abort();  // a predictable session token would be worse than stopping
    }
}

Digest sha256(std::string_view data) {
    Digest d;
    SHA256(reinterpret_cast<const unsigned char*>(data.data()), data.size(), d.data());
    return d;
}

void log(Level level, const char* tag, const char* fmt, ...) {
    char msg[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof msg, fmt, args);
    va_end(args);
    const char letter = level == Level::Info ? 'I' : level == Level::Warn ? 'W' : 'E';
    std::fprintf(stderr, "%c (%lld) %s: %s\n", letter, static_cast<long long>(now_us() / 1000), tag, msg);  // one call: lines stay whole
}

bool post(std::function<void()> fn) {
    if (!server::g_loop) return false;
    server::g_loop->defer(std::move(fn));  // thread-safe; wakes the loop
    return true;
}

bool spawn(const char*, size_t, std::function<void()> fn) {
    try {
        std::thread(std::move(fn)).detach();
        return true;
    } catch (const std::system_error&) {
        return false;
    }
}

namespace {
bool send(int conn, std::string_view bytes, uWS::OpCode op) {
    server::Socket* s = server::find_socket(conn);
    return s && s->send(bytes, op) != server::Socket::DROPPED;
}
}  // namespace

bool ws_send_binary(int conn, std::span<const uint8_t> bytes) {
    return send(conn, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), uWS::OpCode::BINARY);
}

bool ws_send_text(int conn, std::string_view text) { return send(conn, text, uWS::OpCode::TEXT); }

bool ws_send_binaries(int conn, std::span<const std::span<const uint8_t>> messages) {
    server::Socket* s = server::find_socket(conn);
    if (!s) return false;
    // Corked: the frames are gathered and written with one syscall, where each send on its own would make one.
    bool ok = true;
    s->cork([&] {
        for (const std::span<const uint8_t> m : messages) {
            if (!ok) break;
            ok = s->send(std::string_view(reinterpret_cast<const char*>(m.data()), m.size()), uWS::OpCode::BINARY) !=
                 server::Socket::DROPPED;
        }
    });
    return ok;
}

void close_connection(int conn) {
    // Later, not now: closing calls the close handler, and so back into hotel_core, at once.
    server::g_loop->defer([conn] {
        if (server::Socket* s = server::find_socket(conn)) s->end(1000);
    });
}

MemoryStats memory_stats() {
    static std::atomic<size_t> lowest{SIZE_MAX};
    struct sysinfo info {};
    sysinfo(&info);
    const size_t free_bytes = static_cast<size_t>(info.freeram) * info.mem_unit;
    size_t low = lowest.load();
    while (free_bytes < low && !lowest.compare_exchange_weak(low, free_bytes)) {
    }
    return {free_bytes, std::min(low, free_bytes), free_bytes};
}

void activity_pulse() {}

}  // namespace platform
