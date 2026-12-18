#include "core/wipe.hpp"

#include <cstdlib>
#include <cstring>

#include "cJSON.h"
#include "platform/platform.hpp"

namespace core {

void wipe(void* p, size_t n) {
    if (!p || n == 0) return;
    std::memset(p, 0, n);
    // As if the zeroes were read after: the compiler cannot drop the memset of memory it sees freed next.
    asm volatile("" : : "r"(p) : "memory");
}

void wipe(std::string& s) {
    wipe(s.data(), s.capacity());
    s.clear();
}

namespace {

void wiping_free(void* block) {
    wipe(block, platform::allocated_size(block));
    std::free(block);
}

}  // namespace

void wipe_json_on_free() {
    cJSON_Hooks hooks{.malloc_fn = std::malloc, .free_fn = wiping_free};
    cJSON_InitHooks(&hooks);
}

}  // namespace core
