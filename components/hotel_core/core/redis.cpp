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

#include "core/config.hpp"
#include "platform/platform.hpp"

namespace core::redis {

namespace {

const char* TAG = "redis";
constexpr int CONNECT_TIMEOUT_MS = 2000;
constexpr int IO_TIMEOUT_MS = 2000;

struct Request {
    std::vector<Command> commands;
    Done done;
    Result result;
};

// A heap probe named after the request's first command and key, with how many commands it has.
void probe_request(const char* stage, const Request& req) {
    std::string what = stage;
    if (!req.commands.empty()) {
        for (size_t i = 0; i < std::min<size_t>(2, req.commands[0].size()); i++) what.append(" ").append(req.commands[0][i]);
    }
    platform::heap_probe(what, int32_t(req.commands.size()));
}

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

}  // namespace

// One client's connection and queue. config is set before the thread runs and only read by it afterwards; fd is only touched by
// the thread.
struct Client::State {
    Config config;
    const char* name = "redis";
    bool started = false;
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<std::unique_ptr<Request>> queue;  // under mutex
    int fd = -1;

    void disconnect();
    bool send_all(const std::string& data);
    bool connect_now();
    bool exchange(Request& req);
    void run();
};

void Client::State::disconnect() {
    if (fd >= 0) close(fd);
    fd = -1;
}

bool Client::State::send_all(const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        const ssize_t n = send(fd, data.data() + sent, data.size() - sent, 0);
        if (n <= 0) return false;
        sent += size_t(n);
    }
    return true;
}

// Connects with a timeout: a plain blocking connect to a host that is down can wait for many seconds.
bool Client::State::connect_now() {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    const std::string port = std::to_string(config.port);
    if (getaddrinfo(config.host.c_str(), port.c_str(), &hints, &res) != 0 || !res) {
        LOGW(TAG, "cannot resolve %s", config.host.c_str());
        return false;
    }
    fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) {
        freeaddrinfo(res);
        return false;
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    int err = connect(fd, res->ai_addr, res->ai_addrlen);
    freeaddrinfo(res);
    if (err != 0 && errno != EINPROGRESS) {
        disconnect();
        return false;
    }
    if (err != 0) {
        fd_set w;
        FD_ZERO(&w);
        FD_SET(fd, &w);
        timeval tv{CONNECT_TIMEOUT_MS / 1000, (CONNECT_TIMEOUT_MS % 1000) * 1000};
        int so_error = 0;
        socklen_t len = sizeof so_error;
        if (select(fd + 1, nullptr, &w, nullptr, &tv) != 1 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &len) != 0 ||
            so_error != 0) {
            LOGW(TAG, "cannot connect to %s:%d", config.host.c_str(), config.port);
            disconnect();
            return false;
        }
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) & ~O_NONBLOCK);
    timeval io{IO_TIMEOUT_MS / 1000, (IO_TIMEOUT_MS % 1000) * 1000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &io, sizeof io);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &io, sizeof io);

    if (!config.password.empty()) {
        SocketSource src(fd);
        resp::Reply reply;
        if (!send_all(resp::encode({"AUTH", config.password})) || !resp::read_reply(src, reply) ||
            reply.type != resp::Reply::Type::Status) {
            LOGW(TAG, "AUTH refused");
            disconnect();
            return false;
        }
    }
    LOGI(TAG, "%s: connected to %s:%d", name, config.host.c_str(), config.port);
    return true;
}

// One attempt over the current connection, connecting first if needed.
bool Client::State::exchange(Request& req) {
    if (fd < 0 && !connect_now()) return false;
    std::string out;
    for (const Command& c : req.commands) out += resp::encode(c);
    if (!send_all(out)) return false;
    SocketSource src(fd);
    req.result.replies.resize(req.commands.size());
    for (resp::Reply& r : req.result.replies)
        if (!resp::read_reply(src, r)) return false;
    return true;
}

void Client::State::run() {
    for (;;) {
        std::unique_ptr<Request> req;
        {
            std::unique_lock lock(mutex);
            ready.wait(lock, [this] { return !queue.empty(); });
            req = std::move(queue.front());
            queue.pop_front();
        }
        const bool configured = !config.host.empty();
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
        if (platform::heap_probing()) probe_request("redis read", *shared);
        if (!platform::post([shared] {
                if (platform::heap_probing()) probe_request("redis done", *shared);
                shared->done(shared->result);
                if (platform::heap_probing()) probe_request("redis done end", *shared);
            }))
            LOGE(TAG, "result dropped: game thread queue full");
    }
}

void Client::start(Config config, const char* name) {
    if (s_) return;  // once
    s_ = std::make_shared<State>();
    s_->config = std::move(config);
    s_->name = name;
    // The thread keeps the state: a client destroyed before it ends would leave it a dangling one.
    s_->started = platform::spawn(name, 6144, [s = s_] { s->run(); });
    if (!s_->started) LOGE(TAG, "%s: could not start", name);
}

bool Client::query(std::vector<Command> commands, Done done) {
    if (!s_ || !s_->started) return false;
    {
        std::lock_guard lock(s_->mutex);
        if (s_->queue.size() >= REDIS_MAX_QUEUED) {
            LOGW(TAG, "%s: %u requests waiting: one more refused", s_->name, unsigned(REDIS_MAX_QUEUED));
            return false;
        }
        s_->queue.push_back(std::make_unique<Request>(Request{std::move(commands), std::move(done), {}}));
    }
    s_->ready.notify_one();
    return true;
}

namespace {
Client g_client;  // the catalog's: start() and query()
}  // namespace

void start(Config config) { g_client.start(std::move(config), "redis"); }

bool query(std::vector<Command> commands, Done done) { return g_client.query(std::move(commands), std::move(done)); }

}  // namespace core::redis
