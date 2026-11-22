// RCON on Linux: the same JSON lines as on the board's serial port, read from stdin and, when enabled, from TCP on 127.0.0.1. Each
// reader runs on its own thread and hands each line to the game thread, waiting for the reply (which may come after a Redis round
// trip). Replies are "RCON {...}" lines.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <future>
#include <memory>
#include <string>
#include <thread>

#include "platform/platform.hpp"
#include "app.hpp"
#include "rcon/commands.hpp"
#include "server.hpp"

namespace server {

namespace {

const char* TAG = "rcon";
constexpr int MAX_TCP_CLIENTS = 4;

std::atomic<int> g_tcp_clients{0};

std::string run_on_game_thread(std::string line) {
    auto reply = std::make_shared<std::promise<std::string>>();
    std::future<std::string> result = reply->get_future();
    if (!platform::post([line = std::move(line), reply] { app::rcon(line, [reply](const std::string& r) { reply->set_value(r); }); }))
        return rcon::reply_json(rcon::SYSTEM_ERROR, "busy");
    return result.get();
}

// Splits bytes into lines and answers each. write gets each reply line, with its "\n".
template <class Write>
class LineReader {
public:
    explicit LineReader(Write write) : write_(std::move(write)) {}

    void feed(const char* data, size_t n) {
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
            if (too_long_)
                reply(rcon::reply_json(rcon::ERROR, "line too long"));
            else if (!line_.empty())
                reply(run_on_game_thread(line_));
            line_.clear();
            too_long_ = false;
        }
    }

private:
    void reply(const std::string& json) { write_("RCON " + json + "\n"); }

    Write write_;
    std::string line_;
    bool too_long_ = false;
};

void stdin_reader() {
    LineReader reader([](const std::string& out) {
        std::fwrite(out.data(), 1, out.size(), stdout);
        std::fflush(stdout);
    });
    char buf[256];
    ssize_t n;
    while ((n = read(STDIN_FILENO, buf, sizeof buf)) > 0) reader.feed(buf, static_cast<size_t>(n));
}

void tcp_client(int fd) {
    LineReader reader([fd](const std::string& out) {
        for (size_t sent = 0; sent < out.size();) {
            const ssize_t n = send(fd, out.data() + sent, out.size() - sent, MSG_NOSIGNAL);
            if (n <= 0) return;
            sent += static_cast<size_t>(n);
        }
    });
    char buf[256];
    ssize_t n;
    while ((n = recv(fd, buf, sizeof buf, 0)) > 0) reader.feed(buf, static_cast<size_t>(n));
    close(fd);
    g_tcp_clients--;
}

void tcp_listener(int listen_fd) {
    for (;;) {
        const int fd = accept(listen_fd, nullptr, nullptr);
        if (fd < 0) continue;
        if (g_tcp_clients >= MAX_TCP_CLIENTS) {
            close(fd);
            continue;
        }
        g_tcp_clients++;
        std::thread(tcp_client, fd).detach();
    }
}

}  // namespace

void start_rcon(int tcp_port) {
    std::thread(stdin_reader).detach();
    if (tcp_port <= 0) return;
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    const int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(tcp_port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // this machine only
    if (fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || listen(fd, 4) != 0) {
        LOGE(TAG, "cannot listen on 127.0.0.1:%d", tcp_port);
        if (fd >= 0) close(fd);
        return;
    }
    LOGI(TAG, "RCON on 127.0.0.1:%d", tcp_port);
    std::thread(tcp_listener, fd).detach();
}

}  // namespace server
