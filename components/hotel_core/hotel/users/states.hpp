// What the hotel's other modules keep on each user, without the user knowing of them: each module's own struct (the navigator's
// UserNavigator, moderation's UserModeration, ...), made the first time it is asked for, and gone with the user. So the users module
// depends on none of them, and each module's state is declared, saved and loaded by that module (on UserSaving and UserLoading).
//
//   UserNavigator& n = user.state<UserNavigator>();
//
// A module's struct is found by a slot number given it once, the first time any user is asked for it: an index into the user's
// slots, as cheap as a member once made. A const user not given one yet answers with a default one, shared and never changed.
#pragma once

#include <cstddef>
#include <memory>
#include <vector>

namespace hotel {

class UserStates {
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

    static size_t next_slot();  // hotel/users/users.cpp

    template <class T>
    static size_t slot() {
        static const size_t i = next_slot();
        return i;
    }

    std::vector<Slot> slots_;
};

}  // namespace hotel
