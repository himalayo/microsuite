#include "core/packets.hpp"

#include <atomic>
#include <cstdlib>
#include <mutex>
#include <new>

#include "core/config.hpp"

namespace core {

// A chunk's header; its packets follow. refs counts the packets cut from it and not yet released, plus OPEN while packets are still
// being cut from it: then it cannot reach 0, and the game thread counts what it cuts in a plain variable and settles the difference
// once, when it moves on to the next chunk (seal).
struct alignas(alignof(std::max_align_t)) PacketChunk {
    std::atomic<uint32_t> refs;
    uint32_t capacity;  // bytes after the header
    PacketChunk* next_pooled;

    uint8_t* data() { return reinterpret_cast<uint8_t*>(this + 1); }
};

namespace {

constexpr uint32_t OPEN = 1u << 30;  // far more than a chunk's packets
constexpr uint32_t CAPACITY = uint32_t(PACKET_CHUNK - sizeof(PacketChunk));
static_assert(PACKET_CHUNK > sizeof(PacketChunk) + sizeof(Packet) + PACKET_SPACE_MIN, "HOTEL_PACKET_CHUNK too small");

constexpr size_t round_up(size_t n) { return (n + alignof(Packet) - 1) / alignof(Packet) * alignof(Packet); }

// The chunk packets are cut from: game thread only.
PacketChunk* g_open = nullptr;
uint32_t g_used = 0;  // bytes of it cut
uint32_t g_cut = 0;   // packets cut from it

std::mutex g_pool_mutex;
PacketChunk* g_pool = nullptr;  // under g_pool_mutex
size_t g_pooled = 0;            // under g_pool_mutex
std::atomic<size_t> g_live{0};

PacketChunk* new_chunk(uint32_t capacity) {
    void* m = std::malloc(sizeof(PacketChunk) + capacity);
    if (!m) return nullptr;
    g_live.fetch_add(1, std::memory_order_relaxed);
    auto* c = new (m) PacketChunk;
    c->capacity = capacity;
    c->next_pooled = nullptr;
    return c;
}

void retire(PacketChunk* c) {
    if (c->capacity == CAPACITY) {
        std::lock_guard lock(g_pool_mutex);
        if (g_pooled < PACKET_CHUNKS_KEPT) {
            c->next_pooled = g_pool;
            g_pool = c;
            g_pooled++;
            return;
        }
    }
    c->~PacketChunk();
    std::free(c);
    g_live.fetch_sub(1, std::memory_order_relaxed);
}

void release(PacketChunk* c, uint32_t n) {
    // acq_rel: whoever retires it sees every write to its packets, from every thread that released some.
    if (c->refs.fetch_sub(n, std::memory_order_acq_rel) == n) retire(c);
}

PacketChunk* pooled_or_new() {
    {
        std::lock_guard lock(g_pool_mutex);
        if (PacketChunk* c = g_pool) {
            g_pool = c->next_pooled;
            g_pooled--;
            return c;
        }
    }
    return new_chunk(CAPACITY);
}

// Done cutting from the open chunk: from here on it lives as long as its packets.
void seal() {
    if (!g_open) return;
    release(std::exchange(g_open, nullptr), OPEN - g_cut);
}

Packet* place(PacketChunk* c, size_t offset, size_t size) {
    auto* p = new (c->data() + offset) Packet;
    p->next = nullptr;
    p->chunk = c;
    p->size = uint32_t(size);
    return p;
}

}  // namespace

namespace {

// A chunk with room for need bytes more to cut from (a packet's, its header with it): the open one, or a fresh one. False when out of
// memory.
bool room_for(size_t need) {
    if (g_open && g_used + need <= CAPACITY) return true;
    seal();
    PacketChunk* c = pooled_or_new();
    if (!c) return false;
    c->refs.store(OPEN, std::memory_order_relaxed);
    g_open = c;
    g_used = 0;
    g_cut = 0;
    return true;
}

Packet* cut(size_t size) {
    Packet* p = place(g_open, g_used, size);
    g_used += uint32_t(round_up(sizeof(Packet) + size));
    g_cut++;
    return p;
}

}  // namespace

Packet* allocate_packet(size_t size) {
    const size_t need = round_up(sizeof(Packet) + size);
    if (need > CAPACITY) {  // one of its own
        PacketChunk* c = new_chunk(uint32_t(need));
        if (!c) return nullptr;
        c->refs.store(1, std::memory_order_relaxed);
        return place(c, 0, size);
    }
    return room_for(need) ? cut(size) : nullptr;
}

std::span<uint8_t> packet_space() {
    if (!room_for(sizeof(Packet) + PACKET_SPACE_MIN)) return {};
    // Whole multiples of the alignment all: a packet that fits here, rounded up, still ends within the chunk.
    static_assert(CAPACITY % alignof(Packet) == 0 && sizeof(Packet) % alignof(Packet) == 0);
    return {g_open->data() + g_used + sizeof(Packet), CAPACITY - g_used - sizeof(Packet)};
}

Packet* commit_packet(size_t size) { return cut(size); }

void release_packet(Packet* p) { release(p->chunk, 1); }

void PacketList::push(Packet* p) {
    p->next = nullptr;
    (tail_ ? tail_->next : head_) = p;
    tail_ = p;
    size_++;
}

void PacketList::clear() {
    // A run of packets from one chunk, as one connection's usually is, is released at once. Each run is counted before it is
    // released: releasing may free the chunk, and the run's packets with it.
    Packet* p = std::exchange(head_, nullptr);
    tail_ = nullptr;
    size_ = 0;
    while (p) {
        PacketChunk* c = p->chunk;
        uint32_t n = 0;
        for (; p && p->chunk == c; p = p->next) n++;
        release(c, n);
    }
}

PacketArenaStats packet_arena_stats() {
    std::lock_guard lock(g_pool_mutex);
    return {g_live.load(std::memory_order_relaxed), g_pooled};
}

}  // namespace core
