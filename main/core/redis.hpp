// Redis client: one connection, owned by its own task, so a slow or unreachable Redis never blocks the HTTP server's task.
// Configured in secrets.h (REDIS_HOST, REDIS_PORT, REDIS_PASSWORD); with no REDIS_HOST every query fails.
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

void start();

// Sends the commands as one pipeline. When the connection fails partway, the pipeline is sent again once on a new connection, so
// it may run twice: fine for reads, which is all the board does so far. done runs later on the HTTP server's task, like everything else that touches users, with
// either a reply for every command or ok false. False, without calling done, when the request queue is full.
bool query(std::vector<Command> commands, Done done);

}  // namespace core::redis
