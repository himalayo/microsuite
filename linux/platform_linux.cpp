// hotel_core's platform interface on Linux. The game thread runs an event loop of its own; network threads each run one with their
// sockets (server.hpp). Work crosses between them through mailboxes, which wake their loop once however many jobs arrive meanwhile:
// uWebSockets' Loop::defer writes to an eventfd on every call, and one per packet would cost as much as the writes it replaces.
// What the game thread sends goes further: it is queued per network thread, and each queue handed over in one job at the end of
// the game loop's iteration, so a batch of room updates to thousands of connections is a handful of jobs.
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <malloc.h>
#include <sys/sysinfo.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <vector>

#include "platform/platform.hpp"
#include "server.hpp"

namespace server {

namespace {

// Jobs for one loop, from any thread, run on it in the order they came.
class Mailbox {
public:
    void attach(uWS::Loop* loop) { loop_ = loop; }
    bool attached() const { return loop_ != nullptr; }

    void post(Job job) {
        std::unique_lock lock(mutex_);
        jobs_.push_back(std::move(job));
        if (wake_pending_) return;
        wake_pending_ = true;
        lock.unlock();
        loop_->defer([this] { drain(); });
    }

private:
    void drain() {
        std::vector<Job> jobs;
        {
            std::lock_guard lock(mutex_);
            jobs.swap(jobs_);
            wake_pending_ = false;  // jobs posted from here on wake the loop again
        }
        for (Job& job : jobs) job();
    }

    uWS::Loop* loop_ = nullptr;
    std::mutex mutex_;
    std::vector<Job> jobs_;  // under mutex_
    bool wake_pending_ = false;  // under mutex_: a drain is deferred and has not taken the jobs yet
};

constexpr int THREAD_BITS = 6;  // 1 << THREAD_BITS == MAX_NETWORK_THREADS
static_assert(1 << THREAD_BITS == MAX_NETWORK_THREADS);

Mailbox g_game;
Mailbox g_network[MAX_NETWORK_THREADS];
int g_network_threads = 0;
std::atomic<int> g_next_id{1};  // ids are (sequence << THREAD_BITS) | thread, sequences from 1, so never 0 or reused
thread_local int t_index = -1;  // this network thread's index
thread_local std::unordered_map<int, Socket> t_sockets;  // this network thread's open sockets
const auto g_start = std::chrono::steady_clock::now();

// One thing the game thread gave a connection: packets, a text message, or a close.
struct Outgoing {
    int conn;
    int close_code = 0;  // a close, with this code
    core::PacketList packets{};
    std::string text{};  // a text message, when there are no packets and it is not a close
};

std::vector<Outgoing> g_outgoing[MAX_NETWORK_THREADS];  // game thread only: for each network thread, in the order given

template <class S>
void write(S* s, Outgoing& o) {
    using Status = typename S::SendStatus;
    if (o.close_code) {
        s->end(o.close_code);
        return;
    }
    bool dropped = false;
    if (o.packets.empty()) {
        dropped = s->send(o.text, uWS::OpCode::TEXT) == Status::DROPPED;
    } else {
        s->cork([&] {
            for (const core::Packet& p : o.packets) {
                const std::string_view v(reinterpret_cast<const char*>(p.span().data()), p.size);
                if (s->send(v, uWS::OpCode::BINARY) == Status::DROPPED) {
                    dropped = true;
                    break;
                }
            }
        });
        o.packets.clear();  // copied into the socket's buffer or written: their chunks can be reused sooner
    }
    if (dropped) s->end(1011);
}

// On the network thread. Each connection's packets corked: gathered and written with one syscall, where each send on its own would
// make one. A failed write (more than maxBackpressure waiting) closes the connection, as hotel_core would on a false return.
void write(std::vector<Outgoing>& batch) {
    for (Outgoing& o : batch) {
        const Socket* found = find_socket(o.conn);
        if (!found) continue;  // closed meanwhile; its packets are released with the batch
        std::visit([&o](auto* s) { write(s, o); }, *found);
    }
}

// The game loop's post handler, after each iteration: every network thread gets what was queued for it, at once.
void hand_out(uWS::Loop*) {
    for (int i = 0; i < g_network_threads; i++) {
        if (g_outgoing[i].empty()) continue;
        to_network(i, [batch = std::exchange(g_outgoing[i], {})]() mutable { write(batch); });
    }
}

// Game thread. False for an id no network thread owns.
bool queue(Outgoing o) {
    const int owner = owner_of(o.conn);
    if (owner < 0) return false;
    g_outgoing[owner].push_back(std::move(o));
    return true;
}

}  // namespace

void init_game_thread(int network_threads) {
    g_network_threads = network_threads;
    g_game.attach(uWS::Loop::get());
    uWS::Loop::get()->addPostHandler(&g_outgoing, hand_out);
}

void close_socket(int id, int code) { queue({.conn = id, .close_code = code}); }

void run_game_loop() { uWS::Loop::get()->run(); }

void to_game(Job job) { g_game.post(std::move(job)); }

void init_network_thread(int index) {
    t_index = index;
    g_network[index].attach(uWS::Loop::get());
}

int network_index() { return t_index; }

void to_network(int index, Job job) { g_network[index].post(std::move(job)); }

int add_socket(Socket s) {
    const int id = g_next_id.fetch_add(1) << THREAD_BITS | t_index;
    std::visit([id](auto* ws) { ws->getUserData()->id = id; }, s);
    t_sockets[id] = s;
    return id;
}

void remove_socket(int id) { t_sockets.erase(id); }

const Socket* find_socket(int id) {
    auto it = t_sockets.find(id);
    return it == t_sockets.end() ? nullptr : &it->second;
}

int owner_of(int id) {
    const int index = id & (MAX_NETWORK_THREADS - 1);
    return id > 0 && index < g_network_threads ? index : -1;
}

}  // namespace server

namespace platform {

int64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - server::g_start).count();
}

int64_t wall_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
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
    server::to_game(std::move(fn));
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

// All on the game thread, and so in the order hotel_core gave them, closes included: a packet sent just before a close goes first.

bool ws_send_binary(int conn, std::span<const uint8_t> bytes) {
    core::Packet* p = core::allocate_packet(bytes.size());
    if (!p) return false;
    std::copy(bytes.begin(), bytes.end(), p->bytes());
    core::PacketList one;
    one.push(p);
    return ws_send_binaries(conn, std::move(one));
}

bool ws_send_text(int conn, std::string_view text) { return server::queue({.conn = conn, .text = std::string(text)}); }

bool ws_send_binaries(int conn, core::PacketList messages) {
    return server::queue({.conn = conn, .packets = std::move(messages)});
}

void close_connection(int conn) {
    // Later, on the socket's own thread: closing calls the close handler, and so back into hotel_core.
    server::close_socket(conn, 1000);
}

size_t allocated_size(void* block) { return block ? malloc_usable_size(block) : 0; }

bool heap_probing() { return false; }
void heap_probe(std::string_view, int32_t) {}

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
