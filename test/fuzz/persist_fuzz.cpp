// hotel/persist's readers, on what a damaged or hand-edited Redis could hold. The first byte picks:
//   0  user_from_json on the rest
//   1  room_from_json on the rest
//   2+ a whole load: the rest is cut at 0x00 into the load's replies, one per command it sends (the accounts, counters,
//      friendships and friend requests, then each kind of record, in persist.cpp's order), and each at '\n' into its items; a reply
//      with an odd number of items is not one Redis would give, and must be refused. FUZZ_TRACE=1 says whether the hotel loaded.
// A query of any other shape stops the run: the saver asks for something this target does not know, and it would go on fuzzing a
// load that never happens (as it did, answering six commands of fourteen, once the saver kept groups, pets and the rest).
// Checked: nothing crashes; a user or room read once and written again reads back the same (to_json(from_json(x)) settles at
// once); a loaded hotel saves without failing.
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "core/accounts.hpp"
#include "fuzz.hpp"
#include "hotel/hotel.hpp"
#include "hotel/persist/persist.hpp"
#include "world.hpp"

namespace {

using core::resp::Reply;

// Whose listeners write and read each part of a record (hotel/persist/record.hpp). Its users and rooms are not used.
hotel::Hotel& records() {
    static hotel::Hotel h;
    return h;
}

void user_settles(const hotel::User& u) { fuzz::world::user_settles(records(), u); }
void room_settles(const hotel::Room& r) { fuzz::world::room_settles(records(), r); }

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    fuzz::Input in(data, size);
    const uint8_t op = in.u8();
    const std::string_view rest = in.rest();
    if (op == 0) {
        hotel::User u;
        if (hotel::persist::user_from_json(records(), rest, u)) user_settles(u);
        return 0;
    }
    if (op == 1) {
        hotel::Room r;
        if (hotel::persist::room_from_json(records(), rest, r)) room_settles(r);
        return 0;
    }

    bool odd = false;
    int writes = 0, failed_writes = 0;
    auto query = [&](std::vector<core::redis::Command> commands, core::redis::Done done) {
        core::redis::Result r;
        r.ok = true;
        if (fuzz::world::is_load(commands)) {
            r.replies = fuzz::world::saved_replies(rest, commands.size());
            for (const Reply& one : r.replies) odd = odd || one.items.size() % 2 != 0;
        } else if (auto replies = fuzz::world::committed(commands)) {
            writes++;
            for (size_t i = 1; i + 1 < commands.size(); i++) {
                const std::string& name = commands[i][0];
                if (commands[i].size() < 2 || (name != "HSET" && name != "HDEL" && name != "ZADD" && name != "ZREM")) failed_writes++;
            }
            r.replies = std::move(*replies);
        } else {
            __builtin_trap();
        }
        platform::post([r = std::move(r), done = std::move(done)]() mutable { done(r); });
        return true;
    };

    core::AccountStore accounts;
    accounts.add_configured("admin", "x");  // as the platform adds it first: a saved account of that name is skipped
    auto h = std::make_unique<hotel::Hotel>(accounts);
    hotel::persist::Saver saver(*h, {query, "hotel:"});
    bool loaded = false;
    saver.start([&loaded](bool ok) { loaded = ok; });
    fake::run_posted();
    if (odd && loaded) __builtin_trap();  // not the shape HGETALL gives
    static const bool trace = std::getenv("FUZZ_TRACE") != nullptr;
    if (trace) std::fprintf(stderr, "loaded: %s\n", loaded ? "yes" : "no");

    if (loaded) {
        for (const hotel::User& u : h->users) user_settles(u);
        for (const hotel::Room& r : h->rooms.all()) room_settles(r);
        // A change to every loaded user, room and friendship: one transaction, which must go through.
        for (hotel::User& u : h->users) u.set_motto(u.motto() + "!");
        for (hotel::Room& r : h->rooms.all()) h->rooms.changed(r);
        const int32_t next = int32_t(h->users.next_id());
        if (hotel::User* added = h->users.add("fuzz_new_user")) {
            if (added->id < next) __builtin_trap();  // a saved id handed out again
        }
        fake::run_posted();
        if (!saver.idle() || saver.failures() != 0 || writes != 1 || failed_writes != 0) __builtin_trap();
    }
    h.reset();
    fake::run_posted();
    return 0;
}
