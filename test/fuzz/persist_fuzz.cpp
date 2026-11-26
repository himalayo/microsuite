// hotel/persist's readers, on what a damaged or hand-edited Redis could hold. The first byte picks:
//   0  user_from_json on the rest
//   1  room_from_json on the rest
//   2+ a whole load: the rest is cut at 0x00 into the six replies (accounts, users, rooms, friendships, friend_requests, counters),
//      and each at '\n' into its items; a reply with an odd number of items is not one Redis would give, and must be refused
// Checked: nothing crashes; a user or room read once and written again reads back the same (to_json(from_json(x)) settles at
// once); a loaded hotel saves without failing.
#include <memory>
#include <string>
#include <vector>

#include "core/accounts.hpp"
#include "fuzz.hpp"
#include "hotel/hotel.hpp"
#include "hotel/persist/persist.hpp"

namespace {

using core::resp::Reply;

// Whose listeners write and read each part of a record (hotel/persist/record.hpp). Its users and rooms are not used.
hotel::Hotel& records() {
    static hotel::Hotel h;
    return h;
}

// The username is the store's, not read from the JSON: the copy is made in a store, under the same name.
void user_settles(const hotel::User& u) {
    const std::string once = hotel::persist::user_to_json(records(), u);
    hotel::UserStore store;
    hotel::User* again = store.restore(1, u.username().empty() ? "x" : u.username());
    if (!again || !hotel::persist::user_from_json(records(), once, *again)) __builtin_trap();
    std::string twice = hotel::persist::user_to_json(records(), *again);
    if (u.username().empty()) twice = hotel::persist::user_to_json(records(), u);  // nothing to compare the name with
    if (twice != once) __builtin_trap();
}

void room_settles(const hotel::Room& r) {
    const std::string once = hotel::persist::room_to_json(records(), r);
    hotel::Room again;
    if (!hotel::persist::room_from_json(records(), once, again) || hotel::persist::room_to_json(records(), again) != once) __builtin_trap();
}

Reply reply(Reply::Type type, std::string str = {}) {
    Reply r;
    r.type = type;
    r.str = std::move(str);
    return r;
}

std::vector<Reply> replies(std::string_view rest) {
    std::vector<Reply> out(6, reply(Reply::Type::Array));
    size_t i = 0;
    for (size_t at = 0; i < out.size() && at <= rest.size(); i++) {
        size_t end = rest.find('\0', at);
        if (end == std::string_view::npos) end = rest.size();
        const std::string_view part = rest.substr(at, end - at);
        for (size_t p = 0; !part.empty() && p <= part.size();) {
            size_t nl = part.find('\n', p);
            if (nl == std::string_view::npos) nl = part.size();
            out[i].items.push_back(reply(Reply::Type::Bulk, std::string(part.substr(p, nl - p))));
            p = nl + 1;
        }
        at = end + 1;
    }
    return out;
}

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

    const std::vector<Reply> saved = replies(rest);
    bool odd = false;
    for (const Reply& r : saved) odd = odd || r.items.size() % 2 != 0;
    int writes = 0, failed_writes = 0;
    auto query = [&](std::vector<core::redis::Command> commands, core::redis::Done done) {
        core::redis::Result r;
        r.ok = true;
        if (commands.size() == 6 && commands[0][0] == "HGETALL") {
            r.replies = saved;
        } else {  // a transaction: MULTI, QUEUED..., EXEC with an OK for each
            writes++;
            Reply exec = reply(Reply::Type::Array);
            for (size_t i = 0; i < commands.size(); i++) {
                const std::string& name = commands[i][0];
                if (name == "MULTI" || name == "EXEC") continue;
                if (commands[i].size() < 2 || (name != "HSET" && name != "HDEL" && name != "ZADD" && name != "ZREM")) failed_writes++;
                Reply one = reply(Reply::Type::Integer);
                one.integer = 1;
                exec.items.push_back(std::move(one));
            }
            r.replies.assign(commands.size() - 1, reply(Reply::Type::Status, "QUEUED"));
            r.replies.push_back(std::move(exec));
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
