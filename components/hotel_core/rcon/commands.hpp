// RCON commands, modelled on Arcturus's RCON. The platform reads requests, one JSON object per line, from wherever it takes them
// (the USB serial port on the ESP32) and writes each reply line back, prefixed with "RCON ".
//
//   request:  {"key":"giveeffect","data":{"username":"admin","effect_id":7,"duration":3600}}
//   reply:    {"status":0,"message":""}
//
// There is no authentication here: whoever can send requests controls every user.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace rcon {

enum Status { OK = 0, ERROR = 1, USER_NOT_FOUND = 2, SYSTEM_ERROR = 4 };

constexpr size_t MAX_LINE = 256;  // longer requests are refused with "line too long"

// Runs one request and returns its reply. Game thread only.
std::string run(std::string_view line);

// A reply, for the platform's own errors such as a line that is too long.
std::string reply_json(int status, const char* message);

}  // namespace rcon
