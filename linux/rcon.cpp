// RCON on Linux: the same JSON lines as on the board's serial port, read from stdin and, when enabled, from a Unix socket and from
// TCP on 127.0.0.1. Each reader runs on its own thread and hands each line to the game thread, waiting for the reply (which may come
// after a Redis round trip). Replies are "RCON {...}" lines.
//
// stdin is the process's own console, and is trusted. A socket's client must first say the secret, when one is set, in a line of
// its own: {"key":"auth","data":{"secret":"..."}}, answered {"status":0,"message":"authenticated"}. A wrong one is answered after a
// second, and the connection closed; so is a client that says nothing for 10 s, or anything else first. TCP is only offered with
// a secret: anyone on this machine can open a socket to 127.0.0.1. The Unix socket is made with the mode asked for (0600 by
// default: this user only), which is enough without a secret.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "app.hpp"
#include "cJSON.h"
#include "core/crypto.hpp"
#include "platform/platform.hpp"
#include "rcon/commands.hpp"
#include "server.hpp"

namespace server {

namespace {

const char* TAG = "rcon";
constexpr int MAX_CLIENTS = 4;  // on the socket and TCP together
constexpr int AUTH_TIMEOUT_S = 10;
constexpr auto WRONG_SECRET_DELAY = std::chrono::seconds(1);

std::atomic<int> g_clients{0};
std::optional<core::Digest> g_secret;  // the secret's SHA-256, compared in constant time; set before any client is served

std::string run_on_game_thread(std::string line) {
    auto reply = std::make_shared<std::promise<std::string>>();
    std::future<std::string> result = reply->get_future();
    if (!platform::post([line = std::move(line), reply] { app::rcon(line, [reply](const std::string& r) { reply->set_value(r); }); }))
        return rcon::reply_json(rcon::SYSTEM_ERROR, "busy");
    return result.get();
}

// Whether line is {"key":"auth","data":{"secret":S}} with the secret.
bool is_auth(const std::string& line, bool* right) {
    cJSON* j = cJSON_ParseWithLength(line.data(), line.size());
    const char* key = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "key"));
    const char* given = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "data"), "secret"));
    const bool auth = key && std::strcmp(key, "auth") == 0;
    *right = auth && given && g_secret && core::digest_equal(core::sha256(given), *g_secret);
    cJSON_Delete(j);
    return auth;
}

// Splits bytes into lines and answers each. write gets each reply line, with its "\n". feed is false once the connection should
// close.
template <class Write>
class LineReader {
public:
    LineReader(Write write, bool authenticated) : write_(std::move(write)), authenticated_(authenticated) {}

    bool authenticated() const { return authenticated_; }

    bool feed(const char* data, size_t n) {
        for (size_t i = 0; i < n; i++) {
            const char ch = data[i];
            if (ch == '\r') continue;
            if (ch != '\n') {
                if (line_.size() < rcon::MAX_LINE)
                    line_ += ch;
                else
                    too_long_ = true;
                continue;
            }
            bool go_on = true;
            if (too_long_) {
                reply(rcon::reply_json(rcon::ERROR, "line too long"));
                go_on = authenticated_;  // before the secret, as wrong as any other line
            } else if (!line_.empty()) {
                go_on = answer(line_);
            }
            line_.clear();
            too_long_ = false;
            if (!go_on) return false;
        }
        return true;
    }

private:
    bool answer(const std::string& line) {
        bool right = false;
        const bool auth = is_auth(line, &right);
        if (auth && right) {
            authenticated_ = true;
            reply(rcon::reply_json(rcon::OK, "authenticated"));
            return true;
        }
        if (!authenticated_ || auth) {  // anything before the secret, or a wrong one
            LOGW(TAG, "a client %s: closed", auth ? "gave a wrong secret" : "did not give the secret first");
            std::this_thread::sleep_for(WRONG_SECRET_DELAY);
            reply(rcon::reply_json(rcon::ERROR, "not authenticated"));
            return false;
        }
        reply(run_on_game_thread(line));
        return true;
    }

    void reply(const std::string& json) { write_("RCON " + json + "\n"); }

    Write write_;
    bool authenticated_;
    std::string line_;
    bool too_long_ = false;
};

void stdin_reader() {
    LineReader reader(
        [](const std::string& out) {
            std::fwrite(out.data(), 1, out.size(), stdout);
            std::fflush(stdout);
        },
        true);
    char buf[256];
    ssize_t n;
    while ((n = read(STDIN_FILENO, buf, sizeof buf)) > 0) reader.feed(buf, static_cast<size_t>(n));
}

void set_receive_timeout(int fd, int seconds) {
    timeval tv{seconds, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
}

void client(int fd, bool secret_needed) {
    LineReader reader(
        [fd](const std::string& out) {
            for (size_t sent = 0; sent < out.size();) {
                const ssize_t n = send(fd, out.data() + sent, out.size() - sent, MSG_NOSIGNAL);
                if (n <= 0) return;
                sent += static_cast<size_t>(n);
            }
        },
        !secret_needed);
    if (secret_needed) set_receive_timeout(fd, AUTH_TIMEOUT_S);
    char buf[256];
    ssize_t n;
    bool was_authenticated = reader.authenticated();
    while ((n = recv(fd, buf, sizeof buf, 0)) > 0) {
        if (!reader.feed(buf, static_cast<size_t>(n))) break;
        if (reader.authenticated() && !was_authenticated) {
            set_receive_timeout(fd, 0);  // no limit, once it is known
            was_authenticated = true;
        }
    }
    if (n < 0 && !reader.authenticated()) LOGW(TAG, "a client gave no secret within %d s: closed", AUTH_TIMEOUT_S);
    close(fd);
    g_clients--;
}

// Accepts clients on listen_fd for as long as the process runs. describe says who connected, for the log.
void listener(int listen_fd, bool secret_needed, std::string (*describe)(int fd)) {
    for (;;) {
        const int fd = accept(listen_fd, nullptr, nullptr);
        if (fd < 0) continue;
        if (g_clients >= MAX_CLIENTS) {
            close(fd);
            continue;
        }
        g_clients++;
        LOGI(TAG, "client connected: %s", describe(fd).c_str());
        std::thread(client, fd, secret_needed).detach();
    }
}

std::string describe_tcp(int) { return "TCP"; }

std::string describe_unix(int fd) {
    ucred cred{};
    socklen_t size = sizeof cred;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &size) != 0) return "Unix socket";
    return "Unix socket, uid " + std::to_string(cred.uid) + ", pid " + std::to_string(cred.pid);
}

bool listen_tcp(int port) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    const int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // this machine only
    if (fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || listen(fd, 4) != 0) {
        LOGE(TAG, "cannot listen on 127.0.0.1:%d: %s", port, std::strerror(errno));
        if (fd >= 0) close(fd);
        return false;
    }
    LOGI(TAG, "RCON on 127.0.0.1:%d, with the secret", port);
    std::thread(listener, fd, true, describe_tcp).detach();
    return true;
}

// A socket left by a server that is gone is replaced; one a server still answers on, or a file that is not a socket, is not.
bool clear_old_socket(const std::string& path, const sockaddr_un& addr) {
    struct stat st{};
    if (lstat(path.c_str(), &st) != 0) return errno == ENOENT;
    if (!S_ISSOCK(st.st_mode)) {
        LOGE(TAG, "%s exists and is not a socket", path.c_str());
        return false;
    }
    const int probe = socket(AF_UNIX, SOCK_STREAM, 0);
    const bool live = probe >= 0 && connect(probe, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) == 0;
    if (probe >= 0) close(probe);
    if (live) {
        LOGE(TAG, "%s: another server is listening on it", path.c_str());
        return false;
    }
    return unlink(path.c_str()) == 0;
}

bool listen_unix(const std::string& path, mode_t mode, bool secret_needed) {
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof addr.sun_path) {
        LOGE(TAG, "%s: a socket's path may be at most %zu bytes", path.c_str(), sizeof addr.sun_path - 1);
        return false;
    }
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    if (!clear_old_socket(path, addr)) return false;
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    // The mode set on the socket before bind is the file's from the start (less the umask), so it is never more open than asked;
    // chmod after gives exactly the mode asked for.
    if (fd < 0 || fchmod(fd, mode) != 0 || bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 ||
        chmod(path.c_str(), mode) != 0 || listen(fd, 4) != 0) {
        LOGE(TAG, "cannot listen on %s: %s", path.c_str(), std::strerror(errno));
        if (fd >= 0) close(fd);
        return false;
    }
    LOGI(TAG, "RCON on %s (mode %04o%s)", path.c_str(), unsigned(mode), secret_needed ? ", with the secret" : "");
    std::thread(listener, fd, secret_needed, describe_unix).detach();
    return true;
}

}  // namespace

bool start_rcon(const RconConfig& config) {
    if (!config.secret.empty()) g_secret = core::sha256(config.secret);
    std::thread(stdin_reader).detach();
    if (!config.socket_path.empty() && !listen_unix(config.socket_path, config.socket_mode, !config.secret.empty())) return false;
    if (config.tcp_port > 0 && !listen_tcp(config.tcp_port)) return false;
    return true;
}

}  // namespace server
