#include "core/redis.hpp"

#include <fcntl.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>

#include "platform/platform.hpp"

namespace core::redis {

namespace {

const char* TAG = "redis";
constexpr int CONNECT_TIMEOUT_MS = 2000;
constexpr int IO_TIMEOUT_MS = 2000;
constexpr size_t MAX_QUEUED = 16;

struct Request {
    std::vector<Command> commands;
    Done done;
    Result result;
};

// Set once by start(), before the thread runs; read only by it afterwards.
Config g_config;
bool g_started = false;

// Requests waiting for the Redis thread.
std::mutex g_mutex;
std::condition_variable g_ready;
std::deque<std::unique_ptr<Request>> g_queue;

int g_fd = -1;  // the connection; only the Redis thread touches it

// Bytes from the socket, for resp::read_reply.
class SocketSource {
public:
    explicit SocketSource(int fd) : fd_(fd) {}

    bool line(std::string& out) {
        for (;;) {
            if (const size_t at = buf_.find("\r\n"); at != std::string::npos) {
                out = buf_.substr(0, at);
                buf_.erase(0, at + 2);
                return true;
            }
            if (buf_.size() > resp::MAX_BULK || !fill()) return false;
        }
    }
    bool exact(size_t n, std::string& out) {
        while (buf_.size() < n)
            if (!fill()) return false;
        out = buf_.substr(0, n);
        buf_.erase(0, n);
        return true;
    }

private:
    bool fill() {
        char chunk[512];
        const ssize_t n = recv(fd_, chunk, sizeof chunk, 0);
        if (n <= 0) return false;
        buf_.append(chunk, size_t(n));
        return true;
    }

    int fd_;
    std::string buf_;
};

void disconnect() {
    if (g_fd >= 0) close(g_fd);
    g_fd = -1;
}

bool send_all(const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        const ssize_t n = send(g_fd, data.data() + sent, data.size() - sent, 0);
        if (n <= 0) return false;
        sent += size_t(n);
    }
    return true;
}

// Connects with a timeout: a plain blocking connect to a host that is down can wait for many seconds.
bool connect_now() {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    const std::string port = std::to_string(g_config.port);
    if (getaddrinfo(g_config.host.c_str(), port.c_str(), &hints, &res) != 0 || !res) {
        LOGW(TAG, "cannot resolve %s", g_config.host.c_str());
        return false;
    }
    g_fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (g_fd < 0) {
        freeaddrinfo(res);
        return false;
    }
    fcntl(g_fd, F_SETFL, fcntl(g_fd, F_GETFL, 0) | O_NONBLOCK);
    int err = connect(g_fd, res->ai_addr, res->ai_addrlen);
    freeaddrinfo(res);
    if (err != 0 && errno != EINPROGRESS) {
        disconnect();
        return false;
    }
    if (err != 0) {
        fd_set w;
        FD_ZERO(&w);
        FD_SET(g_fd, &w);
        timeval tv{CONNECT_TIMEOUT_MS / 1000, (CONNECT_TIMEOUT_MS % 1000) * 1000};
        int so_error = 0;
        socklen_t len = sizeof so_error;
        if (select(g_fd + 1, nullptr, &w, nullptr, &tv) != 1 || getsockopt(g_fd, SOL_SOCKET, SO_ERROR, &so_error, &len) != 0 ||
            so_error != 0) {
            LOGW(TAG, "cannot connect to %s:%d", g_config.host.c_str(), g_config.port);
            disconnect();
            return false;
        }
    }
    fcntl(g_fd, F_SETFL, fcntl(g_fd, F_GETFL, 0) & ~O_NONBLOCK);
    timeval io{IO_TIMEOUT_MS / 1000, (IO_TIMEOUT_MS % 1000) * 1000};
    setsockopt(g_fd, SOL_SOCKET, SO_RCVTIMEO, &io, sizeof io);
    setsockopt(g_fd, SOL_SOCKET, SO_SNDTIMEO, &io, sizeof io);

    if (!g_config.password.empty()) {
        SocketSource src(g_fd);
        resp::Reply reply;
        if (!send_all(resp::encode({"AUTH", g_config.password})) || !resp::read_reply(src, reply) ||
            reply.type != resp::Reply::Type::Status) {
            LOGW(TAG, "AUTH refused");
            disconnect();
            return false;
        }
    }
    LOGI(TAG, "connected to %s:%d", g_config.host.c_str(), g_config.port);
    return true;
}

// One attempt over the current connection, connecting first if needed.
bool exchange(Request& req) {
    if (g_fd < 0 && !connect_now()) return false;
    std::string out;
    for (const Command& c : req.commands) out += resp::encode(c);
    if (!send_all(out)) return false;
    SocketSource src(g_fd);
    req.result.replies.resize(req.commands.size());
    for (resp::Reply& r : req.result.replies)
        if (!resp::read_reply(src, r)) return false;
    return true;
}

void run() {
    for (;;) {
        std::unique_ptr<Request> req;
        {
            std::unique_lock lock(g_mutex);
            g_ready.wait(lock, [] { return !g_queue.empty(); });
            req = std::move(g_queue.front());
            g_queue.pop_front();
        }
        const bool configured = !g_config.host.empty();
        bool ok = configured && exchange(*req);
        if (!ok && configured) {
            disconnect();  // a connection that Redis or the network dropped since the last request: one retry on a new one
            ok = exchange(*req);
        }
        if (!ok) {
            disconnect();
            req->result.replies.clear();
        }
        req->result.ok = ok;
        std::shared_ptr<Request> shared{std::move(req)};
        if (!platform::post([shared] { shared->done(shared->result); })) LOGE(TAG, "result dropped: game thread queue full");
    }
}

}  // namespace

void start(Config config) {
    g_config = std::move(config);
    g_started = platform::spawn("redis", 6144, run);
    if (!g_started) LOGE(TAG, "could not start");
}

bool query(std::vector<Command> commands, Done done) {
    if (!g_started) return false;
    {
        std::lock_guard lock(g_mutex);
        if (g_queue.size() >= MAX_QUEUED) return false;
        g_queue.push_back(std::make_unique<Request>(Request{std::move(commands), std::move(done), {}}));
    }
    g_ready.notify_one();
    return true;
}

}  // namespace core::redis
