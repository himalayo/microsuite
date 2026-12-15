// The bus between the hotel and one client of its API: two bounded queues of encoded messages (api.proto's FromHotel, to the client;
// ToHotel, to the hotel), and nothing else. Putting a message on either is the only thing one side does to the other: it never
// waits, and a queue that is full refuses it. The hotel takes what is for it on the game thread, a few at a time (Api); the client
// takes what is for it wherever it runs (its own thread, hotel/api/local.hpp). Thread-safe; shared by both sides, so it outlives
// whichever goes first.
#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace hotel::api {

using Bytes = std::vector<uint8_t>;
using Message = std::shared_ptr<const Bytes>;  // shared: an event is encoded once for every client it goes to

class Link {
public:
    static constexpr size_t MAX_QUEUED = 128;  // each way

    // ---- the hotel's side (game thread) ----

    // False when the client's queue is full (it is too slow) or the link is closed.
    bool to_client(Message message);
    // Up to most of what waits for the hotel, oldest first; more: some is left, and the hotel takes it later.
    std::vector<Bytes> for_hotel(size_t most, bool& more);
    // Called (outside the lock, on the client's thread) when what waits for the hotel was nothing and is something: the hotel
    // should come for it. Set once, before the client can send.
    void on_hotel_wake(std::function<void()> wake) { wake_hotel_ = std::move(wake); }

    // ---- the client's side (any thread) ----

    // False when the hotel's queue is full or the link is closed.
    bool to_hotel(Bytes message);
    // All that waits for the client, oldest first.
    std::deque<Message> for_client();
    // Until something waits for the client, or the link closes: false once it is closed.
    bool wait_for_client();
    // Called (outside the lock, on the game thread) when what waits for the client was nothing and is something: for a client that
    // does not wait_for_client. Set once, before the hotel can send.
    void on_client_wake(std::function<void()> wake) { wake_client_ = std::move(wake); }

    // ---- either side ----

    // Nothing more goes either way, and what waits is dropped.
    void close();
    bool closed() const;
    // The hotel's side: true once it was woken and has not come for what waits since (the wake was lost: it comes at housekeeping).
    bool hotel_woken() const;

private:
    mutable std::mutex mutex_;
    std::condition_variable for_client_;
    std::deque<Message> to_client_;
    std::deque<Bytes> to_hotel_;
    bool closed_ = false;
    bool hotel_woken_ = false;
    std::function<void()> wake_hotel_, wake_client_;
};

}  // namespace hotel::api
