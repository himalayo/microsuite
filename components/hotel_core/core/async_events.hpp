// An asynchronous event bus: hAPI's (its spec, "The asynchronous event bus"). Events are values, never references into the hotel:
// publish copies one into the bus's queue and returns, and its listeners hear it later, when the owner drains the bus. They hear
// every event in the order it was published, so events of one key (a user, a room) keep their order. Beside core/events.hpp's
// synchronous bus. Sequences (core/sequences.hpp) are organised on it: their steps, verdicts and commits are its events.
//
//   struct ChatSaid { int32_t user_id; std::string message; };
//   using Bus = core::AsyncEventBus<Hotel, ChatSaid>;
//   bus.wake_with([&] { post a drain to the game thread });  // called as the first event comes in
//   bus.listen<ChatSaid>(log);                                 // void log(Hotel&, const ChatSaid&)
//   bus.publish(ChatSaid{u.id, text});                         // never runs a listener
//   bus.drain(hotel);                                          // on the game thread, later
//
// Bounded: past max_queued an event is dropped, and counted. Listen at start-up. A bus of background work is drained a slice at a
// time (drain_for), so what waits behind it (packets, ticks) runs in between.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "core/clock.hpp"

namespace core {

template <class Context, class... Events>
class AsyncEventBus {
    template <class E>
    static constexpr bool is_event = (std::is_same_v<E, Events> || ...);

public:
    template <class E>
    using Listener = std::function<void(Context&, const E&)>;

    explicit AsyncEventBus(size_t max_queued = 4096) : max_queued_(max_queued) {}
    AsyncEventBus(const AsyncEventBus&) = delete;
    AsyncEventBus& operator=(const AsyncEventBus&) = delete;

    // Called when an event comes into an empty queue while the bus is not draining: the owner then has it drained soon.
    void wake_with(std::function<void()> wake) { wake_ = std::move(wake); }

    // False, adding nothing, while the bus is being drained.
    template <class E>
    bool listen(Listener<E> listener) {
        static_assert(is_event<E>, "not an event of this bus");
        if (draining_) return false;
        std::get<std::vector<Listener<E>>>(listeners_).push_back(std::move(listener));
        return true;
    }

    // Queues the event, unless nobody listens to it or the queue is full (dropped, and counted). Never runs a listener.
    template <class E>
    void publish(E event) {
        static_assert(is_event<E>, "not an event of this bus");
        if (std::get<std::vector<Listener<E>>>(listeners_).empty()) return;
        if (queue_.size() >= max_queued_) {
            dropped_++;
            return;
        }
        queue_.emplace_back(std::in_place_type<E>, std::move(event));
        if (queue_.size() == 1 && !draining_ && wake_) wake_();
    }

    // Tells the listeners of every queued event, in the order they were published, those listeners publish meanwhile included.
    void drain(Context& context) {
        if (draining_) return;
        draining_ = true;
        while (!queue_.empty()) deliver(context);
        draining_ = false;
    }

    // As drain, but stops once budget_us has gone by (after the event that used it up): true when some are left, for another turn.
    bool drain_for(Context& context, int64_t budget_us) {
        if (draining_) return !queue_.empty();
        draining_ = true;
        const int64_t until = now_us() + budget_us;
        while (!queue_.empty()) {
            deliver(context);
            if (now_us() >= until) break;
        }
        draining_ = false;
        return !queue_.empty();
    }

    bool empty() const { return queue_.empty(); }
    uint64_t dropped() const { return dropped_; }

private:
    // The first event, to its listeners.
    void deliver(Context& context) {
        std::variant<Events...> event = std::move(queue_.front());
        queue_.pop_front();
        std::visit(
            [&](const auto& e) {
                using E = std::decay_t<decltype(e)>;
                for (const Listener<E>& listener : std::get<std::vector<Listener<E>>>(listeners_)) listener(context, e);
            },
            event);
    }

    size_t max_queued_;
    std::function<void()> wake_;
    std::deque<std::variant<Events...>> queue_;
    std::tuple<std::vector<Listener<Events>>...> listeners_;
    uint64_t dropped_ = 0;
    bool draining_ = false;
};

}  // namespace core
