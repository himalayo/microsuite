// The commands module's part of the hotel's API (commands.proto): the chat commands its clients serve, as hAPI's Commands service.
// The hotel owns everything about a line before a client sees it, as Arcturus's CommandHandler does: what a command line is, which
// command it is, and whether the user may use it (hotel/common/permissions.hpp's COMMAND_ACCESS). A command is a participant in
// rooms.Chat's Claiming step (hotel/rooms/sequences.hpp), first: the line waits for the client that serves it, so a user's lines keep
// their order, and a client that does not answer in time, or goes, has them said.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/commands/commands.api.hpp"
#include "hotel/rooms/sequences.hpp"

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

// Each client's commands gone with it, and rooms.Chat's Claiming step joined.
void listen(Hotel& h);

// rooms.Chat's Claiming step: the line, when it is a command the user may use, waits for the client that serves it, which is told,
// and the room shown the user stopped typing (later); otherwise CONTINUE (now).
core::Reply dispatch(Hotel& h, RoomChatLine& line, core::Ticket ticket);

// Java's String.split(" "): at each single space, trailing empty parts dropped (" " splits to nothing, "" to one empty part). At most
// max_words, the rest not looked at.
std::vector<std::string> java_split(std::string_view line, size_t max_words = 32);

}  // namespace commands_api
}  // namespace hotel
