// Wiping memory before it is let go, so that what was in it (a password, a session token, a user's record) does not stay readable in
// freed memory for whatever is allocated there next, a crash dump or a heap read past a bug. Any thread.
#pragma once

#include <cstddef>
#include <string>
#include <utility>

namespace core {

// n bytes at p made zero; never left out by the optimiser, as a memset of memory about to be freed may be.
void wipe(void* p, size_t n);
// The whole of the string's buffer (its capacity, not only its size), then the string emptied.
void wipe(std::string& s);

// A string wiped whenever it lets go of its text: destroyed, moved from (a short string's text stays in the buffer it was moved
// out of), or assigned over. For a password held a while: queued for hashing.
class Secret {
public:
    Secret() = default;
    explicit Secret(std::string s) : s_(std::move(s)) { wipe(s); }
    Secret(Secret&& o) noexcept : s_(std::move(o.s_)) { wipe(o.s_); }
    Secret& operator=(Secret&& o) noexcept {
        if (this != &o) {
            wipe(s_);
            s_ = std::move(o.s_);
            wipe(o.s_);
        }
        return *this;
    }
    Secret(const Secret&) = delete;
    Secret& operator=(const Secret&) = delete;
    ~Secret() { wipe(s_); }

    const std::string& str() const { return s_; }

private:
    std::string s_;
};

// From now on every block cJSON frees is wiped first: its trees and the text it prints hold API logins' passwords, session tokens
// and users' saved records. Blocks cJSON allocated before are wiped too (the platform knows their size). Call once at start, before
// other threads use cJSON.
void wipe_json_on_free();

}  // namespace core
