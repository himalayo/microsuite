// Saving the hotel, for a platform that keeps it (Linux; the board does not), in Redis: accounts, users (with their badges, which
// come with their achievements, their furniture, their Habbo Club periods, their avatar effects, their clothing and saved outfits,
// the users they ignore and their saved searches), friendships, friend requests, rooms, groups and their forums, and call-for-help tickets. The hotel keeps
// running on what is in RAM and never waits for it: the Saver listens to the hotel's events (hotel/events.hpp) and the account
// store, notes what changed, and once the event is done writes the current state of each of those records, all in one MULTI/EXEC.
//
// One transaction is written at a time; what changes meanwhile waits for the next one, and a transaction that fails goes back
// into the next one. So Redis always holds the hotel as it was at the end of some event: whatever a crash loses, it loses whole,
// and a trade is either saved on both sides or on neither. Every write sets a record to its current value, so a transaction sent
// twice (the client's retry) is harmless.
//
// Times are saved as Unix seconds. In RAM they are seconds on core::now_us()'s clock, which starts again with the process, so they are
// moved from one to the other as they are loaded and saved (bans' ends, room visits, club periods, effects' activations, when users registered and were last online).
//
// The keys, under the configured prefix (default "hotel:"):
//   accounts          hash  username -> {"salt", "hash", "iterations"}  (salt and hash in hex); a renamed user's moves with them
//   users             hash  id -> the user, as JSON (user_to_json)
//   rooms             hash  id -> the room's saved fields, as JSON
//   groups            hash  id -> the group, its members and whose favourite it is, as JSON (hotel/groups/record.hpp)
//   tickets           hash  id -> an open or picked call for help, as JSON (hotel/moderation/record.hpp)
//   forum_threads     hash  id -> a group forum's thread, as JSON (hotel/forums/record.hpp)
//   forum_posts       hash  id -> a post in one, as JSON
//   forum_views       hash  group id -> who last looked at its forum when, as JSON
//   friendships       hash  "a:b" (a < b) -> "a's relation:b's relation"
//   friend_requests   zset  "from:to", scored by the order they were made in
//   counters          hash  next_user, next_room, next_group, next_ticket, next_forum_thread, next_forum_post,
//                           next_saved_search, next_item, next_badge: the ids the
//                           next ones get, so an id is never given twice
//
// Users, rooms, groups, tickets and the forums' threads, posts and views are kept by id alike: persist.cpp's Saved<T> says, for each, its hash and how its record is
// written and read, and the Saver loads, notes and writes each the same way.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/accounts.hpp"
#include "core/redis.hpp"

namespace hotel {
struct Hotel;
struct User;
struct Room;
}  // namespace hotel

namespace hotel::persist {

// Where the saved hotel is: a core::redis::Client's query, or a test's.
using Query = std::function<bool(std::vector<core::redis::Command>, core::redis::Done)>;

struct Config {
    Query query;
    std::string prefix = "hotel:";
};

// One per hotel; never destroyed before it, as its listeners stay on the hotel's events. Game thread.
class Saver {
public:
    // Saves h and its accounts (Hotel::accounts).
    Saver(Hotel& h, Config config);
    ~Saver();
    Saver(const Saver&) = delete;
    Saver& operator=(const Saver&) = delete;

    // Loads what was saved into the hotel, whose stores must still be empty, and from then on saves every change. done(true) on the
    // game thread once the hotel is loaded and may open. done(false) when it could not be read: nothing was loaded, nothing is
    // saved, and start may be called again. A hotel that opened without loading would hand out ids the saved users already have.
    void start(std::function<void(bool loaded)> done);
    // Once a second: tries again a transaction that failed (Redis down, or the queue full).
    void housekeeping();

    bool saving() const { return saving_; }
    bool idle() const;  // everything that changed is written
    size_t transactions() const { return transactions_; }        // written, since start
    size_t failures() const { return failures_; }                // that failed, since start

private:
    struct Dirty;  // what changed and is to be written (persist.cpp)

    void listen();
    void schedule();
    void commit();
    void committed(bool ok, std::unique_ptr<Dirty> written);
    std::vector<core::redis::Command> transaction(const Dirty& d) const;
    std::string key(const char* name) const { return config_.prefix + name; }

    Hotel& h_;
    core::AccountStore& accounts_;
    Config config_;
    bool loading_ = false;
    bool saving_ = false;
    bool commit_posted_ = false;
    bool in_flight_ = false;
    bool failing_ = false;  // the last transaction failed
    std::unique_ptr<Dirty> dirty_;  // changed since the transaction in flight was made
    size_t transactions_ = 0, failures_ = 0;
};

// A saved user's record, and back: from_json fills in a user just restored into the store. False when the JSON is not a user. The
// record is the user's name and what each module writes into it (UserSaving, UserLoading: hotel/persist/record.hpp), so this
// knows nothing of what a user holds; a room's likewise (RoomSaving, RoomLoading).
std::string user_to_json(Hotel& h, const User& u);
bool user_from_json(Hotel& h, std::string_view json, User& u);
std::string room_to_json(Hotel& h, const Room& r);
bool room_from_json(Hotel& h, std::string_view json, Room& r);

}  // namespace hotel::persist
