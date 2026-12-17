// core::AsyncEventBus and core::Sequences. The bus: never inline, in publish order, what listeners publish while it drains drained too,
// bounded, its owner woken once per batch. Sequences, organised on a bus: nothing moves until it is drained, and anyone may hear the
// moves; straight through in one drain when nobody waits; a waiting participant holds its key and no other; MODIFY, CANCEL, CLAIM;
// deadlines, owners gone, the bound per key; re-checks; a sequence started in commit runs after it.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/async_events.hpp"
#include "core/sequences.hpp"
#include "fake_platform.hpp"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                          \
        }                                                                          \
    } while (0)

// ---- the bus ----

struct Said {
    int user;
    std::string text;
};
struct Left {
    int user;
};

struct World;
using Bus = core::AsyncEventBus<World, Said, Left>;

struct World {
    std::vector<std::string> log;
    Bus* bus = nullptr;
};

void the_bus_is_never_inline() {
    Bus bus(3);
    int wakes = 0;
    bus.wake_with([&wakes] { wakes++; });
    World w{{}, &bus};
    bus.publish(Said{1, "nobody listens"});
    CHECK(bus.empty() && wakes == 0);  // not even queued
    bus.listen<Said>([](World& w, const Said& s) {
        w.log.push_back(std::to_string(s.user) + " " + s.text);
        if (s.text == "bye") w.bus->publish(Left{s.user});  // published while draining: drained too, no wake
    });
    bus.listen<Left>([](World& w, const Left& l) { w.log.push_back(std::to_string(l.user) + " left"); });
    bus.publish(Said{1, "hi"});  // the first: wakes the owner
    bus.publish(Said{2, "yo"});  // queued behind it
    bus.publish(Said{1, "bye"});
    CHECK(wakes == 1 && w.log.empty());  // nobody heard anything yet
    bus.publish(Said{3, "full"});
    CHECK(bus.dropped() == 1);
    bus.drain(w);
    CHECK((w.log == std::vector<std::string>{"1 hi", "2 yo", "1 bye", "1 left"}));
    CHECK(bus.empty() && wakes == 1);
    bus.publish(Said{4, "again"});
    CHECK(wakes == 2);
    // A slice at a time: past its budget, a turn stops after the event that used it up (0: one an event a turn).
    bus.publish(Said{5, "more"});
    w.log.clear();
    CHECK(bus.drain_for(w, 0) && w.log == std::vector<std::string>{"4 again"});
    CHECK(!bus.drain_for(w, 0) && w.log.size() == 2 && bus.empty());
}

// ---- sequences ----

struct Ctx;

struct Line {
    int user = 0;
    std::string text;
};

struct Contract {
    using Key = int;
    using Fields = Line;
    enum class Step : uint8_t { Filter, Ask, Last };
    static constexpr size_t STEPS = 3;
    enum Reason : int32_t { RUDE = 1, MINE };
    static Key key_of(const Line& l) { return l.user; }
    static int64_t deadline_us(Step) { return 1000; }
    static bool recheck(Ctx& c, const Line& l);
    static void commit(Ctx& c, Line& l, const core::Outcome& o);
    static void after(Ctx& c, Line& l, const core::Outcome& o);
};

// What a sequence tells once done, on the same bus as its moves.
struct Done {
    std::string what;
};

using SeqBus = core::AsyncEventBus<Ctx, core::SequenceEvent<Contract>, Done>;
using Seqs = core::Sequences<Ctx, Contract, SeqBus>;

struct Ctx {
    Seqs* seqs = nullptr;
    SeqBus* bus = nullptr;
    std::vector<std::string> done;    // what each sequence came to, in order
    std::vector<std::string> heard;   // what a listener to the bus heard
    std::vector<core::Ticket> asked;  // tickets the asking participant handed out
    int gone = 0;                     // users who left (the re-check fails for them)
    bool echo = false;                // commit starts another sequence
};

const char* kind_name(core::Outcome::Kind k) {
    switch (k) {
        case core::Outcome::Kind::Committed: return "said";
        case core::Outcome::Kind::Claimed: return "claimed";
        case core::Outcome::Kind::Cancelled: return "cancelled";
        case core::Outcome::Kind::Aborted: return "aborted";
    }
    return "?";
}

bool Contract::recheck(Ctx& c, const Line& l) { return l.user != c.gone; }
void Contract::commit(Ctx& c, Line& l, const core::Outcome& o) {
    c.done.push_back(std::to_string(l.user) + " " + l.text + ": " + kind_name(o.kind) + (o.reason ? " " + std::to_string(o.reason) : ""));
    if (c.echo && o.kind == core::Outcome::Kind::Committed && l.text != "echo") {
        c.seqs->start(Line{l.user, "echo"});  // after this one, never inside it
        c.done.push_back("commit done");
    }
}
void Contract::after(Ctx& c, Line& l, const core::Outcome&) { c.bus->publish(Done{l.text}); }

// A world of three steps: Filter rewrites "darn" (MODIFY) and cancels "rude"; Ask waits on owner 7 for lines starting with "!";
// Last claims "mine".
struct Fixture {
    SeqBus bus;
    Seqs seqs;
    Ctx ctx;
    explicit Fixture(size_t max_pending_per_key = 16) : seqs(bus, max_pending_per_key) {
        ctx.seqs = &seqs;
        ctx.bus = &bus;
        seqs.join(Contract::Step::Filter, [](Ctx&, Line& l, core::Ticket) {
            if (l.text == "rude") return core::Reply::now({core::Verdict::Cancel, Contract::RUDE});
            if (l.text == "darn") l.text = "d***";
            return core::Reply::now();
        });
        seqs.join(Contract::Step::Ask, [](Ctx& c, Line& l, core::Ticket t) {
            if (l.text.empty() || l.text[0] != '!') return core::Reply::now();
            c.asked.push_back(t);
            return core::Reply::later(7);
        });
        seqs.join(Contract::Step::Last, [](Ctx&, Line& l, core::Ticket) {
            return l.text == "mine" ? core::Reply::now({core::Verdict::Claim, Contract::MINE}) : core::Reply::now();
        });
    }
    void run() { bus.drain(ctx); }
};

void nothing_runs_until_the_bus_is_drained() {
    Fixture f;
    // Anyone may listen to a sequence's moves; the engine listened first, so it has moved on when they hear one.
    f.bus.listen<core::SequenceEvent<Contract>>([](Ctx& c, const core::SequenceEvent<Contract>& e) {
        using K = core::SequenceEvent<Contract>::Kind;
        const char* kind = e.kind == K::Asked ? "asked" : e.kind == K::Answered ? "answered" : "committing";
        c.heard.push_back(std::string(kind) + " " + std::to_string(e.step));
    });
    f.bus.listen<Done>([](Ctx& c, const Done& d) { c.heard.push_back("done " + d.what); });
    f.seqs.start(Line{1, "hello"});
    CHECK(f.ctx.done.empty() && f.ctx.heard.empty() && f.seqs.pending() == 1);
    f.run();
    CHECK((f.ctx.done == std::vector<std::string>{"1 hello: said"}));
    CHECK((f.ctx.heard == std::vector<std::string>{"asked 0", "answered 0", "asked 1", "answered 1", "asked 2", "answered 2",
                                                   "committing 3", "done hello"}));
    CHECK(f.seqs.pending() == 0);
}

void straight_through_when_nobody_waits() {
    Fixture f;
    f.seqs.start(Line{1, "hello"});
    f.seqs.start(Line{1, "darn"});
    f.seqs.start(Line{1, "rude"});
    f.seqs.start(Line{1, "mine"});
    f.run();
    CHECK((f.ctx.done == std::vector<std::string>{"1 hello: said", "1 d***: said", "1 rude: cancelled 1", "1 mine: claimed 2"}));
    CHECK(f.seqs.pending() == 0);
}

void keys_interleave_in_one_drain() {
    Fixture f;
    f.seqs.start(Line{1, "a1"});
    f.seqs.start(Line{2, "b1"});
    f.seqs.start(Line{1, "a2"});
    f.run();
    // Each key in its order; across keys, as their events came.
    CHECK((f.ctx.done == std::vector<std::string>{"1 a1: said", "2 b1: said", "1 a2: said"}));
}

void a_wait_holds_its_key_only() {
    Fixture f;
    f.seqs.start(Line{1, "!cmd"});
    f.seqs.start(Line{1, "after"});  // behind it
    f.seqs.start(Line{2, "other"});  // another user: goes on
    f.run();
    CHECK((f.ctx.done == std::vector<std::string>{"2 other: said"}));
    CHECK(f.ctx.asked.size() == 1 && f.seqs.waiting(f.ctx.asked[0]));
    const core::Ticket t = f.ctx.asked[0];
    CHECK(!f.seqs.answer(t, 8, {}));        // not its owner
    CHECK(!f.seqs.answer(t + 100, 7, {}));  // no such ticket
    // Continued, with what it carried changed: the steps after it are asked, then what waited behind it runs.
    CHECK(f.seqs.answer(t, 7, {}, [](Line& l) { l.text += "!"; }));
    CHECK(!f.seqs.waiting(t) && !f.seqs.answer(t, 7, {}));  // answered once only
    CHECK(f.ctx.done.size() == 1);                          // on the bus, not yet heard
    f.run();
    CHECK((f.ctx.done == std::vector<std::string>{"2 other: said", "1 !cmd!: said", "1 after: said"}));
    CHECK(f.seqs.pending() == 0);

    // Claimed: never said; and the line behind it waits in its turn, from the first step.
    f.ctx.done.clear();
    f.seqs.start(Line{1, "!a"});
    f.seqs.start(Line{1, "!b"});
    f.run();
    CHECK(f.ctx.asked.size() == 2);  // only the first asked yet
    CHECK(f.seqs.answer(f.ctx.asked[1], 7, {core::Verdict::Claim, Contract::MINE}));
    f.run();
    CHECK(f.ctx.asked.size() == 3 && f.ctx.done == std::vector<std::string>{"1 !a: claimed 2"});
    CHECK(f.seqs.answer(f.ctx.asked[2], 7, {core::Verdict::Cancel, Contract::RUDE}));
    f.run();
    CHECK((f.ctx.done == std::vector<std::string>{"1 !a: claimed 2", "1 !b: cancelled 1"}));
}

void deadlines_owners_and_bounds() {
    Fixture f{2};
    f.seqs.start(Line{1, "!slow"});
    f.run();
    f.seqs.expire(fake::now_us + 999);
    f.run();
    CHECK(f.ctx.done.empty());
    f.seqs.expire(fake::now_us + 1000);  // its deadline: the participant's default, CONTINUE
    f.run();
    CHECK((f.ctx.done == std::vector<std::string>{"1 !slow: said"}));

    // The owner gone: the same.
    f.ctx.done.clear();
    f.seqs.start(Line{1, "!x"});
    f.seqs.start(Line{2, "!y"});
    f.run();
    f.seqs.forget(7);
    f.run();
    CHECK(f.ctx.done.size() == 2 && f.seqs.pending() == 0);

    // Two pending on a key at most, the one under way included: the next is refused, and told so.
    f.ctx.done.clear();
    f.seqs.start(Line{1, "!head"});
    f.seqs.start(Line{1, "one"});
    f.seqs.start(Line{1, "two"});
    f.run();
    const std::string busy = "1 two: cancelled " + std::to_string(core::REASON_BUSY);
    CHECK((f.ctx.done == std::vector<std::string>{busy}));
    f.seqs.forget(7);
    f.run();
    CHECK((f.ctx.done == std::vector<std::string>{busy, "1 !head: said", "1 one: said"}));
}

void rechecked_and_never_nested() {
    Fixture f;
    // The user left while the line waited: aborted, whatever was answered.
    f.seqs.start(Line{3, "!wait"});
    f.run();
    f.ctx.gone = 3;
    CHECK(f.seqs.answer(f.ctx.asked[0], 7, {core::Verdict::Claim, Contract::MINE}));
    f.run();
    CHECK((f.ctx.done == std::vector<std::string>{"3 !wait: aborted"}));

    // Started in commit: it runs once that commit is done, in the same drain.
    f.ctx.done.clear();
    f.ctx.echo = true;
    f.seqs.start(Line{1, "hi"});
    f.run();
    CHECK((f.ctx.done == std::vector<std::string>{"1 hi: said", "commit done", "1 echo: said"}));
}

}  // namespace

int main() {
    struct {
        const char* name;
        void (*fn)();
    } tests[] = {
        {"the_bus_is_never_inline", the_bus_is_never_inline},
        {"nothing_runs_until_the_bus_is_drained", nothing_runs_until_the_bus_is_drained},
        {"straight_through_when_nobody_waits", straight_through_when_nobody_waits},
        {"keys_interleave_in_one_drain", keys_interleave_in_one_drain},
        {"a_wait_holds_its_key_only", a_wait_holds_its_key_only},
        {"deadlines_owners_and_bounds", deadlines_owners_and_bounds},
        {"rechecked_and_never_nested", rechecked_and_never_nested},
    };
    for (const auto& t : tests) {
        const int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
