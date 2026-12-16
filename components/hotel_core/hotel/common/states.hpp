// What the hotel's modules keep on a user or a room without it knowing of them: each module's own struct (the navigator's
// UserNavigator, wired's RoomWired, ...), made the first time it is asked for, and gone with its owner. So the users and rooms modules
// depend on none of them, and each module's state is declared, saved and loaded by that module.
//
//   UserNavigator& n = user.module_state<UserNavigator>();
//   RoomWired& w = room.module_state<RoomWired>();
//
// A module's struct is found by a slot number given it once, the first time any owner of that kind is asked for it: an index into
// the owner's slots, as cheap as a member once made. Users and rooms number their slots apart (States<User>, States<Room>), so a
// user holds no slot for a room's struct. A const owner not given one yet answers with a default one, shared and never changed.
#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <vector>

namespace hotel {

template <class Owner>
class States {
public:
    template <class T>
    T& get() {
        const size_t i = slot<T>();
        if (i >= slots_.size()) slots_.resize(i + 1);
        Slot& s = slots_[i];
        if (!s) s = Slot(new T(), Deleter{[](void* p) { delete static_cast<T*>(p); }});
        return *static_cast<T*>(s.get());
    }

    template <class T>
    const T& get() const {
        const size_t i = slot<T>();
        if (i < slots_.size() && slots_[i]) return *static_cast<const T*>(slots_[i].get());
        static const T none{};
        return none;
    }

private:
    struct Deleter {
        void (*free)(void*) = nullptr;
        void operator()(void* p) const { free(p); }
    };
    using Slot = std::unique_ptr<void, Deleter>;

    static inline std::atomic<size_t> next_slot_{0};

    template <class T>
    static size_t slot() {
        static const size_t i = next_slot_++;
        return i;
    }

    std::vector<Slot> slots_;
};

}  // namespace hotel
