// The HTTP side, transport-neutral: the REST API and the test page. The platform's HTTP server turns each request into a Request,
// calls handle(), and writes the Response back.
//
//   GET  /api/health    {"status":"ok","uptime_s":n}
//   POST /api/login     {"username","password","ttl_s"?} -> {"token","token_type":"Bearer","expires_in"}
//   GET  /api/session   Bearer -> {"user","session_id","expires_in"}
//   POST /api/logout    Bearer -> {"ok":true}; ends the session, which closes its WebSockets
//   GET  /              the test page
// Errors are {"error":"..."}. After a failed login every login is refused (429, Retry-After) for 1, 2, 4 ... 30 s.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace api {

constexpr size_t MAX_BODY = 256;  // a body this long or longer gets 413 and the connection closed, unread

struct Config {
    std::string username;  // the one account allowed to log in
    std::string password;
};

struct Request {
    std::string_view method;         // "GET", "POST", ...
    std::string_view path;           // a query string after '?' is ignored
    std::string_view authorization;  // the Authorization header, empty when missing
    size_t content_length = 0;
    std::string_view body;  // the whole body when content_length < MAX_BODY; the platform does not read longer ones
};

struct Response {
    int status = 200;
    std::string content_type = "application/json";
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;  // besides Content-Type
    bool close = false;  // close the connection after responding, without reading the rest of the request

    const char* status_line() const;  // "200 OK"
};

void start(Config config);

// Game thread.
Response handle(const Request& req);

}  // namespace api
