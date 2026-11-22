// Redis client: each Client is one connection, owned by its own thread, so a slow or unreachable Redis never blocks the game thread.
// Plain POSIX sockets, which lwIP provides on the ESP32. start() and query() are the catalog's client, which every platform has;
// hotel/persist, where a platform saves the hotel, has a Client of its own.
#pragma once

#include <functional>
#include <memory>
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

class Client {
public:
    // Starts its thread, named name; once. Until then, and when the thread could not start, every query is refused.
    void start(Config config, const char* name);
    // Sends the commands as one pipeline, after those queued before them. When the connection fails partway, the pipeline is sent
    // again once on a new connection, so it may run twice: fine for reads, and for writes that set values rather than add to them.
    // done runs later on the game thread, like everything else that touches users, with either a reply for every command or ok
    // false. False, without calling done, when REDIS_MAX_QUEUED requests are waiting already.
    bool query(std::vector<Command> commands, Done done);

private:
    struct State;
    std::shared_ptr<State> s_;
};

void start(Config config);                              // the catalog's client
bool query(std::vector<Command> commands, Done done);  // on it

}  // namespace core::redis
