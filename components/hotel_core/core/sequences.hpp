// Sequences: hAPI's (its spec, "Sequences"). A sequence is a contract-based organisation of asynchronous events on an asynchronous
// event bus (core/async_events.hpp): an action the hotel is about to carry out, as its steps (prepare), in which participants let it
// go on, change it, cancel it or claim it, then its effects (commit), all or nothing, then the events it raises (after). Every move of
// it is an event on the bus, SequenceEvent<Contract>: a participant asked, a participant's answer, the commit. The engine is a
// listener on that bus, and moves a sequence on as the bus delivers its events; nothing of a sequence runs inside start() or
// answer(), which only publish. Anyone may listen to the same events, and hear every step as it is asked and answered.
//
// Sequences of one key (a user) run one after another: one is under way, the others wait behind it. A participant that asked
// someone else (an API client) and waits for their answer holds up its key and no other.
//
// A contract is a type:
//
//   struct Chat {
//       using Key = int32_t;                                  // what orders it
//       struct Fields { ... };                                // values: ids and copies, never references into the hotel
//       enum class Step : uint8_t { Filtering, ..., Flooding };
//       static constexpr size_t STEPS = 5;
//       static Key key_of(const Fields&);
//       static int64_t deadline_us(Step);                     // for a participant that waits
//       static bool recheck(Context&, const Fields&);         // false: ABORTED
//       static void commit(Context&, Fields&, const Outcome&);
//       static void after(Context&, Fields&, const Outcome&); // publishes its events, on the same bus
//   };
//
// A participant joins a step, at start-up, and is asked in the order it joined. Asked, it answers now (Reply::now), changing the
// fields the step lets it change first (MODIFY), or later (Reply::later): it has asked someone, the owner, and answer() is called
// with their verdict before the step's deadline, or expire() gives it the participant's on_timeout. A participant has no effects of
// its own but a step's notice (hAPI's rule 1): what the action does is commit's.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/clock.hpp"

namespace core {

enum class Verdict : uint8_t { Continue, Cancel, Claim };

// Reasons a contract does not give: its own are positive.
inline constexpr int32_t REASON_BUSY = -1;     // too many sequences pending on its key
inline constexpr int32_t REASON_TIMEOUT = -2;  // a participant that cancels on its deadline did not answer

struct Answer {
    Verdict verdict = Verdict::Continue;
    int32_t reason = 0;  // the contract's, for Cancel and Claim (who claimed it)
};

struct Outcome {
    enum class Kind : uint8_t { Committed, Claimed, Cancelled, Aborted };
    Kind kind = Kind::Committed;
    int32_t reason = 0;
    uint8_t step = 0;  // the step it ended at; the number of steps when it passed them all
};

using Ticket = uint64_t;

struct Reply {
    std::optional<Answer> answer;  // empty: asked the owner, who answers later
    uint64_t owner = 0;

    static Reply now(Answer a = {}) { return {a, 0}; }
    static Reply later(uint64_t owner) { return {std::nullopt, owner}; }
};

// A sequence's move, on the bus. Values only: a listener that wants the fields asks the engine for them (Sequences::fields).
template <class Contract>
struct SequenceEvent {
    enum class Kind : uint8_t {
        Asked,       // a participant of a step is asked: step, participant, ticket
        Answered,    // it answered: step, ticket, answer
        Committing,  // the outcome is decided, and is carried out: step (where it ended), outcome
    };
    Kind kind = Kind::Asked;
    uint64_t sequence = 0;
    Ticket ticket = 0;
    uint8_t step = 0;
    uint16_t participant = 0;
    Answer answer;
    Outcome outcome;

    static SequenceEvent asked(uint64_t sequence, Ticket ticket, uint8_t step, uint16_t participant) {
        SequenceEvent e;
        e.kind = Kind::Asked, e.sequence = sequence, e.ticket = ticket, e.step = step, e.participant = participant;
        return e;
    }
    static SequenceEvent answered(uint64_t sequence, Ticket ticket, uint8_t step, Answer answer) {
        SequenceEvent e;
        e.kind = Kind::Answered, e.sequence = sequence, e.ticket = ticket, e.step = step, e.answer = answer;
        return e;
    }
    static SequenceEvent committing(uint64_t sequence, Outcome outcome) {
        SequenceEvent e;
        e.kind = Kind::Committing, e.sequence = sequence, e.step = outcome.step, e.outcome = outcome;
        return e;
    }
};

template <class Context, class Contract, class Bus>
class Sequences {
public:
    using Fields = typename Contract::Fields;
    using Key = typename Contract::Key;
    using Step = typename Contract::Step;
    using Event = SequenceEvent<Contract>;
    using Participant = std::function<Reply(Context&, Fields&, Ticket)>;
    using Modify = std::function<void(Fields&)>;

    // At most max_pending_per_key sequences pending on a key, the one under way included: past it, one is refused (REASON_BUSY).
    explicit Sequences(Bus& bus, size_t max_pending_per_key = 16) : bus_(bus), max_pending_(max_pending_per_key) {
        bus_.template listen<Event>([this](Context& context, const Event& e) { on_event(context, e); });
    }
    Sequences(const Sequences&) = delete;
    Sequences& operator=(const Sequences&) = delete;

    // Joins the step, after those that joined it before. on_timeout: the verdict when it waits past the step's deadline, or its
    // owner goes (forget).
    void join(Step step, Participant p, Answer on_timeout = {}) { steps_[size_t(step)].push_back({std::move(p), on_timeout}); }

    // A new sequence: its first participant asked, on the bus, or, behind its key's others, once they are done.
    void start(Fields fields) {
        const uint64_t id = next_id_++;
        std::deque<uint64_t>& queue = by_key_[Contract::key_of(fields)];
        Running& r = running_.emplace(id, Running{std::move(fields)}).first->second;
        if (queue.size() >= max_pending_) {
            r.queued = false;
            return commit_as(id, {Outcome::Kind::Cancelled, REASON_BUSY, 0});
        }
        queue.push_back(id);
        if (queue.size() == 1) advance(id, r);
    }

    // The owner's verdict on what it was asked, modify applied to the fields first (a MODIFY, or what a claim carries); the answer
    // goes on the bus. False when the ticket is not waiting, or not the owner's: answered already, or too late.
    bool answer(Ticket ticket, uint64_t owner, Answer a, const Modify& modify = {}) {
        for (auto& [id, r] : running_) {
            if (!r.waiting || r.ticket != ticket) continue;
            if (r.owner != owner) return false;
            if (modify) modify(r.fields);
            r.waiting = false;
            bus_.publish(Event::answered(id, ticket, r.step, a));
            return true;
        }
        return false;
    }

    // Every ticket the owner holds answered as its participant's on_timeout: the owner is gone.
    void forget(uint64_t owner) {
        for (auto& [id, r] : running_)
            if (r.waiting && r.owner == owner) answer(r.ticket, owner, r.on_timeout);
    }

    // Every ticket past its deadline answered as its participant's on_timeout.
    void expire(int64_t now_us) {
        for (auto& [id, r] : running_)
            if (r.waiting && r.deadline_us <= now_us) answer(r.ticket, r.owner, r.on_timeout);
    }

    bool waiting(Ticket ticket) const {
        for (const auto& [id, r] : running_)
            if (r.waiting && r.ticket == ticket) return true;
        return false;
    }
    // The sequence's fields while it is pending; nullptr once it is done.
    const Fields* fields(uint64_t sequence) const {
        auto it = running_.find(sequence);
        return it == running_.end() ? nullptr : &it->second.fields;
    }
    size_t pending() const { return running_.size(); }

private:
    struct Joined {
        Participant participant;
        Answer on_timeout;
    };
    struct Running {
        explicit Running(Fields f) : fields(std::move(f)) {}
        Fields fields;
        uint8_t step = 0;
        uint16_t next = 0;      // the participant of the step asked next
        Ticket ticket = 0;      // the ask under way
        bool waiting = false;   // for its owner's answer
        uint64_t owner = 0;
        int64_t deadline_us = 0;
        Answer on_timeout;
        bool queued = true;  // in its key's queue (not when refused)
    };
    using Map = std::unordered_map<uint64_t, Running>;

    // The next participant asked, or, past the last step, the sequence committed as it is.
    void advance(uint64_t id, Running& r) {
        for (; r.step < Contract::STEPS; r.step++, r.next = 0) {
            if (r.next >= steps_[r.step].size()) continue;
            r.ticket = next_ticket_++;
            bus_.publish(Event::asked(id, r.ticket, r.step, r.next));
            r.next++;
            return;
        }
        commit_as(id, {Outcome::Kind::Committed, 0, uint8_t(Contract::STEPS)});
    }

    void commit_as(uint64_t id, Outcome outcome) {
        bus_.publish(Event::committing(id, outcome));
    }

    void on_event(Context& context, const Event& e) {
        auto it = running_.find(e.sequence);
        if (it == running_.end()) return;
        Running& r = it->second;
        switch (e.kind) {
            case Event::Kind::Asked: {
                if (e.ticket != r.ticket) return;
                const Joined& j = steps_[e.step][e.participant];
                const Reply reply = j.participant(context, r.fields, e.ticket);
                if (reply.answer) {
                    bus_.publish(Event::answered(e.sequence, e.ticket, e.step, *reply.answer));
                    return;
                }
                r.waiting = true;
                r.owner = reply.owner;
                r.deadline_us = now_us() + Contract::deadline_us(Step(e.step));
                r.on_timeout = j.on_timeout;
                return;
            }
            case Event::Kind::Answered:
                if (e.ticket != r.ticket) return;
                if (e.answer.verdict == Verdict::Continue) return advance(e.sequence, r);
                return commit_as(e.sequence, {e.answer.verdict == Verdict::Claim ? Outcome::Kind::Claimed : Outcome::Kind::Cancelled,
                                              e.answer.reason, r.step});
            case Event::Kind::Committing:
                return finish(context, it, e.outcome);
        }
    }

    // Re-checked, carried out, told; then the next of its key under way.
    void finish(Context& context, typename Map::iterator it, Outcome outcome) {
        const uint64_t id = it->first;
        Running done = std::move(it->second);
        running_.erase(it);
        if (!Contract::recheck(context, done.fields)) outcome = {Outcome::Kind::Aborted, 0, outcome.step};
        Contract::commit(context, done.fields, outcome);
        Contract::after(context, done.fields, outcome);
        if (!done.queued) return;
        auto q = by_key_.find(Contract::key_of(done.fields));
        if (q == by_key_.end()) return;
        if (!q->second.empty() && q->second.front() == id) q->second.pop_front();
        if (q->second.empty()) return void(by_key_.erase(q));
        if (auto n = running_.find(q->second.front()); n != running_.end()) advance(n->first, n->second);
    }

    Bus& bus_;
    size_t max_pending_;
    std::vector<Joined> steps_[Contract::STEPS];
    Map running_;                                           // every sequence pending, by id
    std::unordered_map<Key, std::deque<uint64_t>> by_key_;  // per key: the one under way first, the rest behind it
    uint64_t next_id_ = 1;
    Ticket next_ticket_ = 1;
};

}  // namespace core
