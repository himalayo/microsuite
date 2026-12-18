#include "core/hasher.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

#include "core/accounts.hpp"
#include "core/config.hpp"
#include "core/wipe.hpp"
#include "platform/platform.hpp"

namespace core::hasher {

namespace {

const char* TAG = "hasher";

struct Job {
    Secret password;
    Salt salt;
    Done done;
};

// The thread waits on these for good, so they are never destroyed: at exit, destroying a condition variable that a thread waits on
// blocks until it stops waiting, which this one never does.
struct Queue {
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<Job> jobs;  // under mutex
};
Queue& g_queue = *new Queue;
bool g_started = false;  // set once by start(), on the game thread
size_t g_pending = 0;    // game thread only: up in hash(), down when a result has been delivered

void run() {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(g_queue.mutex);
            g_queue.ready.wait(lock, [] { return !g_queue.jobs.empty(); });
            job = std::move(g_queue.jobs.front());
            g_queue.jobs.pop_front();
        }
        auto digest = std::make_shared<Digest>(pbkdf2_sha256(job.password.str(), job.salt, PASSWORD_ITERATIONS));
        job.password = Secret{};  // wiped now, not when the next job is taken
        auto done = std::make_shared<Done>(std::move(job.done));
        // A dropped result would leave its HTTP request unanswered for good (on the ESP32, holding the socket), so wait for room.
        while (!platform::post([digest, done] {
            g_pending--;
            (*done)(*digest);
        }))
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

}  // namespace

bool start() {
    if (g_started) return true;
    g_started = platform::spawn("hasher", 4096, run);
    if (!g_started) LOGE(TAG, "could not start: logins and registrations will be refused");
    return g_started;
}

bool hash(std::string password, const Salt& salt, Done done) {
    if (!g_started || g_pending >= MAX_PENDING_HASHES) return false;
    g_pending++;
    {
        std::lock_guard lock(g_queue.mutex);
        g_queue.jobs.push_back({Secret{std::move(password)}, salt, std::move(done)});
    }
    g_queue.ready.notify_one();
    return true;
}

size_t pending() { return g_pending; }

}  // namespace core::hasher
