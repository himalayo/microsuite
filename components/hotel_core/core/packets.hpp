// The packet arena: serialized packets waiting to be sent, cut one after another from chunks of PACKET_CHUNK bytes, instead of one
// malloc each. A chunk goes back to a small pool once its last packet is sent, and is cut from again; a pool that is full frees it.
// A packet too big for a chunk gets one of its own, freed when it is sent.
//
// Packets are cut on the game thread only, and can be released on any thread: on Linux, the network thread that wrote them. That
// is the point of it: glibc's malloc, freeing on another thread what one thread allocated, serializes them on a lock, and per packet
// that cost more than the threads saved. Releasing a run of packets from one chunk costs one atomic subtraction.
#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <utility>

namespace core {

struct PacketChunk;

// One packet: this header, then its size bytes.
struct Packet {
    Packet* next;  // in its PacketList
    PacketChunk* chunk;
    uint32_t size;

    uint8_t* bytes() { return reinterpret_cast<uint8_t*>(this + 1); }
    std::span<const uint8_t> span() const { return {reinterpret_cast<const uint8_t*>(this + 1), size}; }
};

// A packet of size bytes, to write its bytes into and then push onto a PacketList, or release_packet. Game thread. nullptr when out
// of memory.
Packet* allocate_packet(size_t size);
void release_packet(Packet* p);  // any thread

// For a packet whose size is known only once it is written: the open chunk's free bytes, where the next packet's would go, at least
// PACKET_SPACE_MIN of them (a fresh chunk is begun when fewer are left). Write the packet there, then commit_packet(size) cuts it from
// the first size bytes; or write nothing, or more than there is room for, and commit nothing: the space stays free. Nothing else may
// be cut between the two. Game thread. Empty when out of memory.
constexpr size_t PACKET_SPACE_MIN = 256;
std::span<uint8_t> packet_space();
Packet* commit_packet(size_t size);  // size at most packet_space()'s

// Packets in order, owned: they are released when the list is destroyed or cleared, on whatever thread that is. A connection's
// outbox, and what a platform is handed to send. Move-only.
class PacketList {
public:
    PacketList() = default;
    PacketList(PacketList&& o) noexcept { take(o); }
    PacketList& operator=(PacketList&& o) noexcept {
        if (this != &o) {
            clear();
            take(o);
        }
        return *this;
    }
    PacketList(const PacketList&) = delete;
    PacketList& operator=(const PacketList&) = delete;
    ~PacketList() { clear(); }

    void push(Packet* p);
    void clear();
    bool empty() const { return head_ == nullptr; }
    size_t size() const { return size_; }

    class Iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = Packet;
        using difference_type = std::ptrdiff_t;
        using pointer = const Packet*;
        using reference = const Packet&;

        explicit Iterator(const Packet* p = nullptr) : p_(p) {}
        const Packet& operator*() const { return *p_; }
        const Packet* operator->() const { return p_; }
        Iterator& operator++() {
            p_ = p_->next;
            return *this;
        }
        Iterator operator++(int) {
            Iterator old = *this;
            p_ = p_->next;
            return old;
        }
        bool operator==(const Iterator&) const = default;

    private:
        const Packet* p_;
    };
    Iterator begin() const { return Iterator(head_); }
    Iterator end() const { return Iterator(); }

private:
    void take(PacketList& o) {
        head_ = std::exchange(o.head_, nullptr);
        tail_ = std::exchange(o.tail_, nullptr);
        size_ = std::exchange(o.size_, 0);
    }

    Packet* head_ = nullptr;
    Packet* tail_ = nullptr;
    size_t size_ = 0;
};

// For tests and logs; approximate while other threads release.
struct PacketArenaStats {
    size_t chunks_live;  // allocated and not freed: the open one, those still holding packets, and the pool's
    size_t chunks_pooled;
};
PacketArenaStats packet_arena_stats();

}  // namespace core
