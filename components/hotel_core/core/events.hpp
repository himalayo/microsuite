// A typed event bus: one listener list per event type, all in one object. Listeners run in the order they were added, synchronously,
// on the game thread, inside publish. Whatever owns the bus decides when an event is published: right away, or batched up and
// published once the current event is done (as the hotel does with user changes, hotel/users/user_events.hpp).
//
//   struct Joined { User& user; };
//   using Events = core::EventBus<Hotel, Joined, Left>;
//   events.listen<Joined>(greet);            // void greet(Hotel&, const Joined&)
//   events.publish(hotel, Joined{user});
//
// Context is handed to every listener, so a listener needs nothing global. Listen at start-up: adding a listener to an event while
// that event is being published is refused.
#pragma once

#include <functional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace core {

template <class Context, class... Events>
class EventBus {
    template <class E>
    static constexpr bool is_event = (std::is_same_v<E, Events> || ...);

public:
    template <class E>
    using Listener = std::function<void(Context&, const E&)>;

    // False, adding nothing, while E is being published.
    template <class E>
    bool listen(Listener<E> listener) {
        static_assert(is_event<E>, "not an event of this bus");
        List<E>& l = std::get<List<E>>(lists_);
        if (l.publishing) return false;
        l.listeners.push_back(std::move(listener));
        return true;
    }

    // Tells every listener of E, in the order they were added. A listener may publish other events, and this one again.
    template <class E>
    void publish(Context& context, const E& event) {
        static_assert(is_event<E>, "not an event of this bus");
        List<E>& l = std::get<List<E>>(lists_);
        const bool outer = !std::exchange(l.publishing, true);
        for (const Listener<E>& listener : l.listeners) listener(context, event);
        if (outer) l.publishing = false;
    }

    template <class E>
    size_t listener_count() const {
        static_assert(is_event<E>, "not an event of this bus");
        return std::get<List<E>>(lists_).listeners.size();
    }

private:
    template <class E>
    struct List {
        std::vector<Listener<E>> listeners;
        bool publishing = false;
    };
    std::tuple<List<Events>...> lists_;
};

}  // namespace core
