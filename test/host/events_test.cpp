// core::EventBus: listeners in the order added, each event type on its own, publishing from a listener, and no listening while
// publishing.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/events.hpp"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                          \
        }                                                                          \
    } while (0)

struct Log {
    std::vector<std::string> lines;
};
struct Ping {
    int n;
};
struct Pong {
    int n;
};
using Bus = core::EventBus<Log, Ping, Pong>;

void in_order_and_by_type() {
    Bus bus;
    Log log;
    bus.publish(log, Ping{0});  // nobody listening: nothing happens
    CHECK(bus.listen<Ping>([](Log& l, const Ping& p) { l.lines.push_back("first " + std::to_string(p.n)); }));
    CHECK(bus.listen<Ping>([](Log& l, const Ping& p) { l.lines.push_back("second " + std::to_string(p.n)); }));
    CHECK(bus.listen<Pong>([](Log& l, const Pong& p) { l.lines.push_back("pong " + std::to_string(p.n)); }));
    CHECK(bus.listener_count<Ping>() == 2 && bus.listener_count<Pong>() == 1);
    bus.publish(log, Ping{1});
    bus.publish(log, Pong{2});
    CHECK(log.lines == (std::vector<std::string>{"first 1", "second 1", "pong 2"}));
}

struct Context {
    Log log;
    core::EventBus<Context, Ping, Pong>* bus;
};

void publishing_from_a_listener() {
    core::EventBus<Context, Ping, Pong> bus;
    Context ctx{{}, &bus};
    bus.listen<Ping>([](Context& c, const Ping& p) {
        c.log.lines.push_back("ping " + std::to_string(p.n));
        c.bus->publish(c, Pong{p.n});                   // another event
        if (p.n > 0) c.bus->publish(c, Ping{p.n - 1});  // and this one again
        // Not while Ping is being published; Pong is free.
        CHECK(!c.bus->listen<Ping>([](Context&, const Ping&) {}));
    });
    bus.listen<Pong>([](Context& c, const Pong& p) { c.log.lines.push_back("pong " + std::to_string(p.n)); });
    bus.publish(ctx, Ping{1});
    CHECK(ctx.log.lines == (std::vector<std::string>{"ping 1", "pong 1", "ping 0", "pong 0"}));
    CHECK(bus.listener_count<Ping>() == 1);
    CHECK(bus.listen<Ping>([](Context&, const Ping&) {}));  // after it: fine again
}

}  // namespace

int main() {
    struct {
        const char* name;
        void (*fn)();
    } tests[] = {{"in_order_and_by_type", in_order_and_by_type}, {"publishing_from_a_listener", publishing_from_a_listener}};
    for (const auto& t : tests) {
        const int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
