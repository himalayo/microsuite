#include "core/redis.hpp"

#include <fcntl.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <memory>

#include "core/server.hpp"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "secrets.h"

#ifndef REDIS_HOST
#define REDIS_HOST ""
#endif
#ifndef REDIS_PORT
#define REDIS_PORT 6379
#endif
#ifndef REDIS_PASSWORD
#define REDIS_PASSWORD ""
#endif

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

QueueHandle_t g_requests = nullptr;
int g_fd = -1;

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
    const std::string port = std::to_string(REDIS_PORT);
    if (getaddrinfo(REDIS_HOST, port.c_str(), &hints, &res) != 0 || !res) {
        ESP_LOGW(TAG, "cannot resolve %s", REDIS_HOST);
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
            ESP_LOGW(TAG, "cannot connect to %s:%d", REDIS_HOST, REDIS_PORT);
            disconnect();
            return false;
        }
    }
    fcntl(g_fd, F_SETFL, fcntl(g_fd, F_GETFL, 0) & ~O_NONBLOCK);
    timeval io{IO_TIMEOUT_MS / 1000, (IO_TIMEOUT_MS % 1000) * 1000};
    setsockopt(g_fd, SOL_SOCKET, SO_RCVTIMEO, &io, sizeof io);
    setsockopt(g_fd, SOL_SOCKET, SO_SNDTIMEO, &io, sizeof io);

    if (REDIS_PASSWORD[0] != '\0') {
        SocketSource src(g_fd);
        resp::Reply reply;
        if (!send_all(resp::encode({"AUTH", REDIS_PASSWORD})) || !resp::read_reply(src, reply) ||
            reply.type != resp::Reply::Type::Status) {
            ESP_LOGW(TAG, "AUTH refused");
            disconnect();
            return false;
        }
    }
    ESP_LOGI(TAG, "connected to %s:%d", REDIS_HOST, REDIS_PORT);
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

// Runs on the server task.
void deliver(void* arg) {
    std::unique_ptr<Request> req{static_cast<Request*>(arg)};
    req->done(req->result);
}

void task(void*) {
    for (;;) {
        Request* req = nullptr;
        if (xQueueReceive(g_requests, &req, portMAX_DELAY) != pdTRUE) continue;
        bool ok = REDIS_HOST[0] != '\0' && exchange(*req);
        if (!ok && REDIS_HOST[0] != '\0') {
            disconnect();  // a connection that Redis or the network dropped since the last request: one retry on a new one
            ok = exchange(*req);
        }
        if (!ok) {
            disconnect();
            req->result.replies.clear();
        }
        req->result.ok = ok;
        if (!core::g_server || httpd_queue_work(core::g_server, deliver, req) != ESP_OK) {
            ESP_LOGE(TAG, "result dropped: server work queue full");
            delete req;
        }
    }
}

}  // namespace

void start() {
    g_requests = xQueueCreate(16, sizeof(Request*));
    if (!g_requests || xTaskCreate(task, "redis", 6144, nullptr, 5, nullptr) != pdPASS) ESP_LOGE(TAG, "could not start");
}

bool query(std::vector<Command> commands, Done done) {
    if (!g_requests) return false;
    auto req = new Request{std::move(commands), std::move(done), {}};
    if (xQueueSend(g_requests, &req, 0) != pdTRUE) {
        delete req;
        return false;
    }
    return true;
}

}  // namespace core::redis
