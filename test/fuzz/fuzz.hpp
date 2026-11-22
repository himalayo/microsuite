// Shared by the fuzz targets in test/fuzz. Each is a libFuzzer target (LLVMFuzzerTestOneInput) on hotel_core and the host tests'
// fake platform (test/host/fake_platform.*): scripts/fuzz.sh builds them with clang and runs them; scripts/host_test.sh builds them
// with g++ and replay_main.cpp, and replays the seeds and the saved crashes, so a fixed crash stays fixed.
//
// A target reads its input as a run of operations, each starting with a byte that picks what to do; Input hands out the bytes and
// gives zeros once they run out, so every input is a valid run.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/hasher.hpp"
#include "fake_platform.hpp"

namespace fuzz {

class Input {
public:
    Input(const uint8_t* data, size_t size) : p_(data), end_(data + size) {}

    bool empty() const { return p_ >= end_; }
    uint8_t u8() { return p_ < end_ ? *p_++ : 0; }
    uint16_t u16() {
        const uint16_t hi = u8();
        return uint16_t(hi << 8 | u8());
    }
    int32_t i32() {
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) v = v << 8 | u8();
        return int32_t(v);
    }
    // Up to n bytes, fewer at the end.
    std::string_view bytes(size_t n) {
        n = std::min(n, size_t(end_ - p_));
        const std::string_view s(reinterpret_cast<const char*>(p_), n);
        p_ += n;
        return s;
    }
    std::string_view rest() { return bytes(size_t(end_ - p_)); }

private:
    const uint8_t* p_;
    const uint8_t* end_;
};

// Runs the posted work until none is left, waiting for the hashing thread's answers too (a login, a registration): they are posted
// when the hash is done.
inline void drain() {
    for (int i = 0; i < 100000; i++) {
        fake::run_posted();
        if (core::hasher::pending() == 0) break;
        std::this_thread::sleep_for(std::chrono::microseconds(20));
    }
    fake::run_posted();
}

// A packet as a client sends it: [int32 length][int16 header][body].
inline std::vector<uint8_t> packet(uint16_t header, std::string_view body) {
    const uint32_t size = uint32_t(body.size() + 2);
    std::vector<uint8_t> p = {uint8_t(size >> 24), uint8_t(size >> 16), uint8_t(size >> 8), uint8_t(size), uint8_t(header >> 8),
                              uint8_t(header)};
    p.insert(p.end(), body.begin(), body.end());
    return p;
}

}  // namespace fuzz
