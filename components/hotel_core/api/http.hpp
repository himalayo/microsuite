// The HTTP side, transport-neutral: the REST API and the test page. The platform's HTTP server turns each request into a Request,
// calls handle(), and writes the Response it is given back, then or later (see Reply).
//
//   GET  /api/health    {"status":"ok","uptime_s":n}
//   POST /api/login     {"username","password","ttl_s"?} -> {"token","token_type":"Bearer","expires_in"}
//   POST /api/register  {"username","password","ttl_s"?} -> 201, as /api/login: a new account (core/accounts.hpp), logged in.
//                       400 invalid_username or invalid_password, 409 username_taken, 503 too_many_accounts
// Login and register answer once the password is hashed, on the hashing thread (core/hasher.hpp): 503 busy when it is full.
//   GET  /api/session   Bearer -> {"user","session_id","expires_in"}
//   POST /api/logout    Bearer -> {"ok":true}; ends the session, which closes its WebSockets
//   GET  /              the test page
// Errors are {"error":"..."}. After a failed login every login is refused (429, Retry-After) for 1, 2, 4 ... 30 s. Registering
// is not: it fails without hashing anything, or adds one of the few accounts there is room for.
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace api {

constexpr size_t MAX_BODY = 256;  // a body this long or longer gets 413 and the connection closed, unread

struct Config {
    std::string username;  // an account that exists from the start (core::AccountStore::add_configured)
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

// Sends a response. A platform's reply writes it to the request's connection; it is called exactly once, on the game thread, either
// before handle() returns or later (a login, once its password is hashed). Until then the platform keeps the request open, and
// it must cope with the client having gone meanwhile.
using Reply = std::function<void(Response)>;

void start(Config config);

// Game thread. Nothing in req is used after it returns.
void handle(const Request& req, Reply reply);

}  // namespace api
