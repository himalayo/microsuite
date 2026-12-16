// The commands module's part of the hotel's API (commands.proto): the chat commands its clients serve, as hAPI's Commands service.
// The hotel owns everything about a line before a client sees it, as Arcturus's CommandHandler does: what a command line is, which
// command it is, and whether the user may use it (hotel/common/permissions.hpp's COMMAND_ACCESS). The line is held as the rooms
// module holds an intercepted one (hotel/rooms/api.hpp), so a user's lines keep their order, and a client that does not answer in
// time, or goes, has them said.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/commands/commands.api.hpp"

namespace hotel {

struct Room;
struct RoomUnit;

namespace commands_api {

struct Command {
    api::ClientId client;
    std::vector<std::string> keys;
    std::string permission;
    std::string default_ranks;
};

struct State {
    std::vector<Command> commands;  // in the order registered: the first with a key is the one
};

// Each client's commands gone with it, and the lines said aloud (CommandOffered, hotel/events.hpp) dispatched.
void listen(Hotel& h);

// The line said aloud (said as the packet had it; message as it would be said), when it is a command the user may use: held for
// the client that serves it, which is told, and the room shown the user stopped typing. True then.
bool dispatch(Hotel& h, Room& room, RoomUnit& unit, std::string_view said, const std::string& message, int32_t emotion, int32_t bubble,
              bool shout);

// Java's String.split(" "): at each single space, trailing empty parts dropped (" " splits to nothing, "" to one empty part). At most
// max_words, the rest not looked at.
std::vector<std::string> java_split(std::string_view line, size_t max_words = 32);

}  // namespace commands_api
}  // namespace hotel
