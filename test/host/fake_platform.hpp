// A platform for the host tests (see platform/platform.hpp): time is set by hand, posted work waits until the test runs it, and
// sent messages and closed connections are recorded.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace fake {

extern int64_t now_us;

struct Sent {
    int conn;
    std::vector<uint8_t> bytes;
    bool text;  // ws_send_text rather than ws_send_binary
};
extern std::vector<Sent> sent;   // every message sent, in order
extern std::vector<int> closed;  // every close_connection, in order
extern bool send_fails;          // sends return false while set

// Runs the posted work, including anything it posts, until none is left. Returns how many ran.
int run_posted();

void reset();

}  // namespace fake
