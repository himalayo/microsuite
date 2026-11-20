// Redis client: one connection, owned by its own thread, so a slow or unreachable Redis never blocks the game thread. Plain POSIX
// sockets, which lwIP provides on the ESP32.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/resp.hpp"

namespace core::redis {

using Command = std::vector<std::string>;  // {"HMGET", "clothing:1", "name", "setid"}

struct Result {
    bool ok = false;                  // false when Redis could not be reached or answered something unreadable
    std::vector<resp::Reply> replies;  // one per command, in order, when ok
};

using Done = std::function<void(Result&)>;

struct Config {
    std::string host;  // empty: every query fails
    int port = 6379;
    std::string password;  // empty: no AUTH
};

void start(Config config);

// Sends the commands as one pipeline. When the connection fails partway, the pipeline is sent again once on a new connection, so
// it may run twice: fine for reads, which is all the board does so far. done runs later on the game thread, like everything else that touches users, with
// either a reply for every command or ok false. False, without calling done, when the request queue is full.
bool query(std::vector<Command> commands, Done done);

}  // namespace core::redis
