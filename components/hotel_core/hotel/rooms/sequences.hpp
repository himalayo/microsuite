// The rooms module's sequences (core/sequences.hpp) and the events they raise once done, all on the rooms' asynchronous bus
// (core/async_events.hpp, h.rooms.async_events). A feature takes part in a sequence by joining one of its steps at start-up
// (h.rooms.chat.join); it may hear every step of it, and how it ended, on the bus.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/async_events.hpp"
#include "core/sequences.hpp"

namespace hotel {

struct Hotel;

// ---- rooms.Chat: a user talks or shouts in a room (hAPI's spec, "Example: rooms.Chat"; hotel/rooms/chat.cpp) ----

struct RoomChatLine {
    int32_t room_id = 0;
    int32_t user_id = 0;
    std::string said;     // as the packet had it: what a command is read from
    std::string message;  // as it will be said
    int32_t emotion = 0;
    int32_t bubble = 0;
    bool shout = false;
    std::string reply;  // a claiming command's, whispered to the user
};

struct ChatSequence {
    using Key = int32_t;  // the speaker
    using Fields = RoomChatLine;
    enum class Step : uint8_t {
        Filtering,  // the room's word filter (rooms), and trimmed: message
        Checking,   // muted in the room (rooms): CANCEL MUTED
        Claiming,   // the chat commands (commands), then the API's clients that intercept the line (rooms): CLAIM, or wait
        Hearing,    // a wired trigger in the room that would hear it (wired): CLAIM WIRED
        Flooding,   // the room's chat protection (rooms): CANCEL FLOOD
    };
    static constexpr size_t STEPS = 5;
    enum Reason : int32_t { MUTED = 1, FLOOD, COMMAND, PLUGIN, WIRED };
    static constexpr int64_t DEADLINE_US = 2'000'000;

    static Key key_of(const RoomChatLine& l) { return l.user_id; }
    static int64_t deadline_us(Step) { return DEADLINE_US; }
    static bool recheck(Hotel& h, const RoomChatLine& l);  // the speaker is still in the room they said it in
    static void commit(Hotel& h, RoomChatLine& l, const core::Outcome& outcome);
    static void after(Hotel& h, RoomChatLine& l, const core::Outcome& outcome);
};

// ---- what the rooms tell once it is done ----

// The user said something in the room (Talk, Shout or Whisper; to: who a whisper was to, otherwise 0), as they wrote it, and what
// came of it: what moderation logs (Arcturus's chatlogs_room), heard or not.
struct ChatSaid {
    int64_t at_s = 0;  // on core::now_us's clock
    int32_t room_id = 0;
    int32_t user_id = 0;
    int32_t to = 0;
    std::string message;
    core::Outcome outcome;
};

// ---- the rooms' asynchronous bus: every move of their sequences, and what is told once they are done, in one order ----

using RoomAsyncEvents = core::AsyncEventBus<Hotel, core::SequenceEvent<ChatSequence>, ChatSaid>;
using ChatSequences = core::Sequences<Hotel, ChatSequence, RoomAsyncEvents>;

}  // namespace hotel
