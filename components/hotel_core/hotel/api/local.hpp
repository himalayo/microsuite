// A client of the hotel's API in the hotel's process (the chat commands, wired): its side of a Link (link.hpp), run on a thread
// of its own, so nothing it does, however slow, holds up the hotel. Its requests are encoded and queued for the hotel; the
// answers and events the hotel queues for it are decoded on its thread, each answer to the callback given with its request and
// each event to on_event. What they point at lasts while the callback runs.
//
// Made and destroyed on the game thread (destroying it waits for its thread to finish what it is doing). Everything else is
// called from its own thread, or before anything was sent.
#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "hotel/api/api.hpp"

namespace hotel::api {

class Local {
public:
    using Done = std::function<void(const hotel_api_Answer&)>;
    using OnEvent = std::function<void(const hotel_api_Event&)>;

    // Where the client's side runs: its own thread (a task on the board), or posted to the game thread, after whatever the hotel is
    // doing, for tests that must run the same way every time (a client that is slow there holds the hotel up: tests only).
    enum class Runs { OwnThread, Posted };
    struct Options {
        Runs runs = Runs::OwnThread;
        const char* name = "api client";
        size_t stack_bytes = 12 * 1024;
        Grants grants = {};  // what it may ask (api.hpp): nothing, unless granted
    };

    Local(Api& api, Options options);
    ~Local();
    Local(const Local&) = delete;
    Local& operator=(const Local&) = delete;

    // The request; done, when given, gets its answer. False: the hotel would not take it (its queue is full, or the client was
    // disconnected), and done is not called.
    bool call(const hotel_api_Request& request, Done done = {});
    // From now on, the events of these modules (hotel_api_Event_rooms_tag...).
    bool subscribe(std::vector<uint32_t> modules);
    // Set before anything is sent: nothing is told before then.
    void on_event(OnEvent f) { on_event_ = std::move(f); }
    bool connected() const { return !link_->closed(); }

private:
    void pump();  // what waits for the client, handled

    Api& api_;
    std::shared_ptr<Link> link_;
    ClientId id_;
    std::mutex mutex_;  // pending_, next_id_: a request may be sent from another thread than the one answers come on
    uint32_t next_id_ = 1;
    std::vector<std::pair<uint32_t, Done>> pending_;
    OnEvent on_event_;
    // Its thread, when it has one: done once it has stopped.
    struct Thread {
        std::mutex mutex;
        std::condition_variable stopped_cv;
        bool stopped = false;
    };
    std::shared_ptr<Thread> thread_;
};

}  // namespace hotel::api
