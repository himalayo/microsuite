// core::PacketList and the packet arena, with the board's sizes (4096 byte chunks, 2 kept): packets keep their bytes, chunks are
// reused and the pool stays capped, a big packet gets a chunk of its own, lists move, and another thread can release them; and
// packets written in place (packet_space, commit_packet) are cut like the others.
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <span>
#include <thread>
#include <utility>

#include "core/config.hpp"
#include "core/packets.hpp"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                          \
        }                                                                          \
    } while (0)

// n packets of size bytes, each filled with its index.
core::PacketList make(int n, size_t size) {
    core::PacketList list;
    for (int i = 0; i < n; i++) {
        core::Packet* p = core::allocate_packet(size);
        if (!p) std::abort();
        std::memset(p->bytes(), i & 0xff, size);
        list.push(p);
    }
    return list;
}

bool intact(const core::PacketList& list, size_t size) {
    int i = 0;
    for (const core::Packet& p : list) {
        if (p.size != size) return false;
        for (uint8_t b : p.span())
            if (b != (i & 0xff)) return false;
        i++;
    }
    return true;
}

void bytes_and_order() {
    core::PacketList a = make(3, 10);
    core::PacketList b = make(2, 7);  // interleaved in the same chunk
    CHECK(a.size() == 3 && b.size() == 2);
    CHECK(intact(a, 10) && intact(b, 7));
    a.clear();
    CHECK(a.empty() && a.size() == 0);
    CHECK(intact(b, 7));
}

void chunks_reused_and_pool_capped() {
    {
        core::PacketList many = make(400, 100);  // about 13 chunks' worth
        CHECK(intact(many, 100));
        CHECK(core::packet_arena_stats().chunks_live >= 10);
    }
    // Released: the open chunk lives on, and the pool keeps 2 of the others.
    const core::PacketArenaStats s = core::packet_arena_stats();
    CHECK(s.chunks_pooled == core::PACKET_CHUNKS_KEPT);
    CHECK(s.chunks_live == 1 + core::PACKET_CHUNKS_KEPT);
    {
        core::PacketList again = make(100, 100);  // the pooled chunks are cut from before any new one
        CHECK(intact(again, 100));
    }
    CHECK(core::packet_arena_stats().chunks_live == 1 + core::PACKET_CHUNKS_KEPT);
}

void big_packet_has_its_own_chunk() {
    const size_t before = core::packet_arena_stats().chunks_live;
    core::PacketList list = make(1, 3 * core::PACKET_CHUNK);
    CHECK(intact(list, 3 * core::PACKET_CHUNK));
    CHECK(core::packet_arena_stats().chunks_live == before + 1);
    list.clear();
    CHECK(core::packet_arena_stats().chunks_live == before);  // freed, not pooled
    core::Packet* p = core::allocate_packet(2 * core::PACKET_CHUNK);
    CHECK(p != nullptr);
    core::release_packet(p);
    CHECK(core::packet_arena_stats().chunks_live == before);
}

void moving_lists() {
    core::PacketList a = make(5, 20);
    core::PacketList b = std::move(a);
    CHECK(a.empty() && b.size() == 5 && intact(b, 20));
    core::PacketList c = make(2, 20);
    c = std::move(b);  // c's own two are released
    CHECK(b.empty() && c.size() == 5 && intact(c, 20));
    c = std::move(c);
    CHECK(c.size() == 5);
}

void released_on_another_thread() {
    for (int round = 0; round < 20; round++) {
        core::PacketList list = make(300, 50);
        std::thread t([l = std::move(list)]() mutable {
            if (!intact(l, 50)) std::abort();
            l.clear();
        });
        core::PacketList meanwhile = make(50, 50);  // the game thread keeps cutting while the other releases
        CHECK(intact(meanwhile, 50));
        t.join();
    }
    CHECK(core::packet_arena_stats().chunks_live == 1 + core::PACKET_CHUNKS_KEPT);
}

// n packets of size bytes, each filled with its index, written into packet_space and then committed; after each, junk written past
// it and not committed (a compose that did not fit) must not show.
core::PacketList make_in_place(int n, size_t size) {
    core::PacketList list;
    for (int i = 0; i < n; i++) {
        std::span<uint8_t> space = core::packet_space();
        if (space.size() < size) {  // what send does: allocate it the old way
            core::Packet* p = core::allocate_packet(size);
            if (!p) std::abort();
            std::memset(p->bytes(), i & 0xff, size);
            list.push(p);
            continue;
        }
        std::memset(space.data(), i & 0xff, size);
        core::Packet* p = core::commit_packet(size);
        list.push(p);
        std::span<uint8_t> rest = core::packet_space();
        std::memset(rest.data(), 0xEE, std::min(rest.size(), size_t(64)));  // written, never committed
    }
    return list;
}

void written_in_place() {
    std::span<uint8_t> space = core::packet_space();
    CHECK(space.size() >= core::PACKET_SPACE_MIN);
    CHECK(core::packet_space().data() == space.data());  // nothing committed: the same space again
    core::PacketList a = make_in_place(3, 10);
    core::PacketList b = make(2, 7);  // cut the old way, from the same chunk
    core::PacketList c = make_in_place(2, 13);
    CHECK(a.size() == 3 && b.size() == 2 && c.size() == 2);
    CHECK(intact(a, 10) && intact(b, 7) && intact(c, 13));
    CHECK(a.begin()->chunk == c.begin()->chunk);
    for (const core::Packet& p : a) CHECK(p.span().data() == reinterpret_cast<const uint8_t*>(&p + 1));
}

void space_left_is_never_too_little() {
    // Fill the open chunk until less than PACKET_SPACE_MIN would be left: packet_space begins a fresh chunk instead.
    core::PacketList list;
    const core::PacketChunk* first = nullptr;
    for (int i = 0; i < 1000; i++) {
        std::span<uint8_t> space = core::packet_space();
        CHECK(space.size() >= core::PACKET_SPACE_MIN);
        core::Packet* p = core::commit_packet(100);
        if (!first) first = p->chunk;
        list.push(p);
        if (p->chunk != first) break;
    }
    CHECK(list.size() > 1 && list.size() < 1000);
}

void in_place_released_on_another_thread() {
    for (int round = 0; round < 20; round++) {
        core::PacketList list = make_in_place(300, 50);
        std::thread t([l = std::move(list)]() mutable {
            if (!intact(l, 50)) std::abort();
            l.clear();
        });
        core::PacketList meanwhile = make_in_place(50, 50);
        CHECK(intact(meanwhile, 50));
        t.join();
    }
    CHECK(core::packet_arena_stats().chunks_live == 1 + core::PACKET_CHUNKS_KEPT);
}

}  // namespace

int main() {
    struct {
        const char* name;
        void (*fn)();
    } tests[] = {{"bytes_and_order", bytes_and_order},
                 {"chunks_reused_and_pool_capped", chunks_reused_and_pool_capped},
                 {"big_packet_has_its_own_chunk", big_packet_has_its_own_chunk},
                 {"moving_lists", moving_lists},
                 {"released_on_another_thread", released_on_another_thread},
                 {"written_in_place", written_in_place},
                 {"space_left_is_never_too_little", space_left_is_never_too_little},
                 {"in_place_released_on_another_thread", in_place_released_on_another_thread}};
    for (const auto& t : tests) {
        const int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
