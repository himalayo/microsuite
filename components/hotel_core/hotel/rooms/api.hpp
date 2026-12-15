// The rooms module's part of the hotel's API (rooms.proto): its requests, and the lines it holds for the clients that intercept
// what is said (the chat commands): a line said starting with a client's prefix is that client's to take, or to give back to be
// said, before anyone hears it. A user's lines are said in the order they said them: what they say while one of theirs is held
// waits behind it. A client that has not given its verdict by HELD_US has it given back for it, so a slow client delays a
// user's chat by that much at most, and nobody else's.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/rooms/rooms.pb.h"

namespace hotel {

struct Room;
struct RoomUnit;

namespace rooms_api {

struct Interceptor {
    api::ClientId client;
    std::string prefix;
};

inline constexpr int64_t HELD_US = 2'000'000;

// A line held for its client's verdict (or, client 0, only behind the user's line before it), with what speaking it takes.
struct HeldLine {
    enum class Verdict { Waiting, Said, Taken };
    uint32_t id;
    api::ClientId client;
    int32_t user_id, room_id;
    std::string message;  // as it would be said: filtered and trimmed
    int32_t emotion, bubble;
    bool shout;
    int64_t deadline_us;  // platform::now_us
    Verdict verdict = Verdict::Waiting;
};

struct State {
    std::vector<Interceptor> interceptors;  // in the order they asked: the first whose prefix the line starts with has it
    std::vector<HeldLine> held;  // in the order they were said
    uint32_t next_line = 1;
};

void serve(Hotel& h, const api::Reply& reply, const hotel_rooms_Request& request);
void listen(Hotel& h);

// The line, said aloud by the unit (said as the packet had it; message as it would be said), held when it is a command a client
// serves (hotel/commands/api.hpp) or a client intercepts it: true then, and it is said once the client gives it back, or never.
bool intercept(Hotel& h, Room& room, RoomUnit& unit, std::string_view said, const std::string& message, int32_t emotion, int32_t bubble,
               bool shout);

// The line held for the client's verdict, behind the user's lines held before it: its id.
uint32_t hold(Hotel& h, Room& room, RoomUnit& unit, api::ClientId client, const std::string& message, int32_t emotion, int32_t bubble,
              bool shout);
// The verdict on a line the client holds: taken, never said; given back, said once the user's lines before it are. False when it
// has none waiting (given back already, for it was too late).
bool give(Hotel& h, api::ClientId client, uint32_t line_id, bool taken);

}  // namespace rooms_api
}  // namespace hotel
