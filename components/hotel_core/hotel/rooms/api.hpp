// The rooms module's part of the hotel's API (rooms.proto): its requests, and the clients that intercept what is said: a line said
// starting with a client's prefix is that client's to take (CLAIM), or to give back to be said (CONTINUE), in rooms.Chat's Claiming
// step (hotel/rooms/sequences.hpp). A user's lines are said in the order they said them: what they say while one of theirs is held
// waits behind it. A client that has not given its verdict by HELD_US has it given back for it, so a slow client delays a
// user's chat by that much at most, and nobody else's.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/rooms/rooms.api.hpp"
#include "hotel/rooms/sequences.hpp"

namespace hotel {

struct Room;
struct RoomUnit;

namespace rooms_api {

struct Interceptor {
    api::ClientId client;
    std::string prefix;
};

// How long a client has to give its verdict on a line it intercepts: rooms.Chat's step deadline.
inline constexpr int64_t HELD_US = ChatSequence::DEADLINE_US;

struct State {
    std::vector<Interceptor> interceptors;  // in the order they asked: the first whose prefix the line starts with has it
};

// The clients that intercept lines, joined to rooms.Chat's Claiming step (after the chat commands); a client gone, the lines it
// held given back for it.
void listen(Hotel& h);

}  // namespace rooms_api
}  // namespace hotel
