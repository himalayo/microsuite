// RCON commands, modelled on Arcturus's RCON. The platform reads requests, one JSON object per line, from wherever it takes them
// (the USB serial port on the ESP32) and writes each reply line back, prefixed with "RCON ".
//
//   request:  {"key":"giveeffect","data":{"username":"admin","effect_id":7,"duration":3600}}
//   reply:    {"status":0,"message":""}
//
// Most commands reply at once; those that ask Redis reply once it has answered, so on a source that does not wait for each reply
// before sending the next request (the serial port) replies can come out of order.
//
// There is no authentication here: whoever can send requests controls every user.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace hotel {
struct Hotel;
namespace api {
class Api;
class Grants;
class Client;
}  // namespace api
}  // namespace hotel

namespace rcon {

enum Status { OK = 0, ERROR = 1, USER_NOT_FOUND = 2, SYSTEM_ERROR = 4 };

constexpr size_t MAX_LINE = 256;  // longer requests are refused with "line too long"

// Called once with the reply, on the game thread: during run, or later.
using Done = std::function<void(const std::string& reply)>;

// Runs one request. Game thread only.
void run(hotel::Hotel& h, std::string_view line, Done done);

// A reply, for the platform's own errors such as a line that is too long.
std::string reply_json(int status, const char* message);

// What RCON's client of the hotel's API may ask: alerts, disconnecting and muting users, badges and currencies given.
hotel::api::Grants grants();

// RCON's client of the hotel's API (hotel/api/local.hpp), on a thread of its own: Arcturus's alertuser, disconnect, hotelalert,
// muteuser, givebadge, givecredits, givepixels and givepoints go through it, with what grants() allows, and reply once the hotel
// has answered. Made on the game thread once the hotel is, and kept until before it is destroyed; without one those answer
// SYSTEM_ERROR.
class Client {
public:
    explicit Client(hotel::api::Api& api);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

private:
    std::unique_ptr<hotel::api::Client> client_;
};

}  // namespace rcon
