// The REST API and the /ws endpoint, as a client on the internet can reach them: requests with any method, path, Authorization and
// body, and /ws connections that open, send text and close. One account ("Fuzzer") exists, and a token for it is at hand, so the
// fuzzer can reach what a logged-in client can. Logins and registrations are hashed on the real hashing thread, and answered when
// it is done.
//
// Each operation: [op] then
//   op % 5 == 0  an HTTP request: [method][path][auth][uint8 n][n bytes of body]; method, path and auth each pick from a short list
//                (the last item of each: n more bytes of the input instead)
//   op % 5 == 1  /ws connection 1 + op / 5 % 4 opens
//   op % 5 == 2  it sends [uint16 n][n bytes] (up to ws::MAX_FRAME)
//   op % 5 == 3  it closes
//   op % 5 == 4  housekeeping, [uint8 s] seconds later
// Checked: every request gets exactly one answer, once the hashing thread is done, with a real HTTP status.
#include <string>

#include "api/http.hpp"
#include "api/json_ws.hpp"
#include "core/accounts.hpp"
#include "core/sessions.hpp"
#include "fuzz.hpp"

namespace {

constexpr const char* METHODS[] = {"GET", "POST", "PUT", ""};
constexpr const char* PATHS[] = {"/api/login", "/api/register", "/api/session", "/api/logout", "/api/health", "/", "/api/login?x=1"};

int g_requests = 0, g_replies = 0;

void start_once() {
    static bool started = false;
    if (started) return;
    started = true;
    api::start({"admin", "admin password"});
    ws::start();
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    start_once();
    // Each input starts with the same accounts, and none of the sessions or login back-off of the one before.
    fuzz::drain();
    fake::now_us += 3600 * int64_t(1000000);
    core::g_sessions.end_expired();
    core::g_accounts.clear();
    core::g_accounts.add_configured("admin", "admin password");
    core::g_accounts.add("Fuzzer", "fuzzer password");
    char token[65];
    if (!core::g_accounts.find("Fuzzer") || !core::g_sessions.create("Fuzzer", 600, token)) __builtin_trap();  // the setup must take
    const std::string bearer = std::string("Bearer ") + token;
    bool open[4] = {};

    fuzz::Input in(data, size);
    while (!in.empty()) {
        const uint8_t op = in.u8();
        const int conn = 1 + op / 5 % 4;
        switch (op % 5) {
            case 0: {
                const size_t m = in.u8() % std::size(METHODS), p = in.u8() % (std::size(PATHS) + 1), a = in.u8() % 4;
                const std::string method = m + 1 < std::size(METHODS) ? METHODS[m] : std::string(in.bytes(in.u8() % 8));
                const std::string path = p < std::size(PATHS) ? PATHS[p] : std::string(in.bytes(in.u8() % 32));
                const std::string auth = a == 0 ? "" : a == 1 ? bearer : a == 2 ? "Bearer nonsense" : std::string(in.bytes(in.u8()));
                const std::string body(in.bytes(in.u8()));
                // The platform reads a body only below MAX_BODY; content_length is what the client claimed.
                const size_t claimed = in.u8() == 0 ? api::MAX_BODY + in.u8() : body.size();
                g_requests++;
                api::handle({method, path, auth, claimed, claimed < api::MAX_BODY ? std::string_view(body) : ""},
                            [](api::Response r) {
                                if (r.status < 100 || r.status > 599) __builtin_trap();
                                g_replies++;
                            });
                break;
            }
            case 1:
                if (!open[conn - 1]) open[conn - 1] = ws::on_open(conn);
                break;
            case 2: {
                const std::string text(in.bytes(in.u16() % (ws::MAX_FRAME + 1)));
                if (!open[conn - 1]) break;
                const bool keep = text.empty() ? ws::on_unsupported_frame(conn) : ws::on_message(conn, text);
                if (!keep) {
                    ws::on_closed(conn);
                    open[conn - 1] = false;
                }
                break;
            }
            case 3:
                if (open[conn - 1]) ws::on_closed(conn);
                open[conn - 1] = false;
                break;
            case 4:
                fake::now_us += int64_t(in.u8()) * 1000000;
                core::g_sessions.end_expired();
                ws::housekeeping(fake::now_us);
                break;
        }
        fuzz::drain();
        if (g_replies != g_requests) __builtin_trap();  // a request left unanswered, or answered twice
        fake::sent.clear();
    }
    for (int c = 1; c <= 4; c++)
        if (open[c - 1]) ws::on_closed(c);
    fuzz::drain();
    fake::sent.clear();
    fake::closed.clear();
    return 0;
}
