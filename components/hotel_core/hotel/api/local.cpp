#include "hotel/api/local.hpp"

#include <algorithm>

#include "hotel/api/codec.hpp"
#include "platform/platform.hpp"

namespace hotel::api {

namespace {
constexpr const char* TAG = "api";
}

Local::Local(Api& api, Options options) : api_(api), link_(std::make_shared<Link>()) {
    if (options.runs == Runs::OwnThread) {
        thread_ = std::make_shared<Thread>();
        const bool started = platform::spawn(options.name, options.stack_bytes, [this, link = link_, thread = thread_] {
            while (link->wait_for_client()) pump();
            std::lock_guard lock(thread->mutex);
            thread->stopped = true;
            thread->stopped_cv.notify_all();
        });
        if (!started) {
            LOGE(TAG, "no thread for %s: it runs on the game thread", options.name);
            thread_.reset();
            options.runs = Runs::Posted;
        }
    }
    if (options.runs == Runs::Posted) {
        link_->on_client_wake([this, weak = std::weak_ptr<Link>(link_)] {
            platform::post([this, weak] {
                const std::shared_ptr<Link> l = weak.lock();
                if (l && !l->closed()) pump();
            });
        });
    }
    id_ = api_.connect(link_, std::move(options.grants));
}

Local::~Local() {
    api_.disconnect(id_);  // the link closed: its thread stops once it is done with what it is handling
    link_->close();
    if (!thread_) return;
    std::unique_lock lock(thread_->mutex);
    thread_->stopped_cv.wait(lock, [this] { return thread_->stopped; });
}

bool Local::call(const hotel_api_Request& request, Done done) {
    hotel_api_ToHotel message = hotel_api_ToHotel_init_zero;
    message.which_message = hotel_api_ToHotel_request_tag;
    message.message.request = request;
    message.message.request.id = 0;
    if (done) {
        std::lock_guard lock(mutex_);
        message.message.request.id = next_id_++;
        if (next_id_ == 0) next_id_ = 1;
        pending_.emplace_back(message.message.request.id, std::move(done));
    }
    Bytes bytes;
    if (encode(hotel_api_ToHotel_fields, &message, bytes) && link_->to_hotel(std::move(bytes))) return true;
    if (message.message.request.id) {
        std::lock_guard lock(mutex_);
        std::erase_if(pending_, [id = message.message.request.id](const auto& p) { return p.first == id; });
    }
    return false;
}

bool Local::subscribe(std::vector<uint32_t> modules) {
    hotel_api_ToHotel message = hotel_api_ToHotel_init_zero;
    message.which_message = hotel_api_ToHotel_subscribe_tag;
    message.message.subscribe = {.modules_count = pb_size_t(modules.size()), .modules = modules.data()};
    Bytes bytes;
    return encode(hotel_api_ToHotel_fields, &message, bytes) && link_->to_hotel(std::move(bytes));
}

void Local::pump() {
    for (const Message& bytes : link_->for_client()) {
        const Decoded<hotel_api_FromHotel> message(hotel_api_FromHotel_fields, *bytes);
        if (!message.ok()) continue;
        if (message->which_message == hotel_api_FromHotel_event_tag) {
            if (on_event_) on_event_(message->message.event);
            continue;
        }
        const hotel_api_Answer& answer = message->message.answer;
        Done done;
        {
            std::lock_guard lock(mutex_);
            const auto it = std::ranges::find(pending_, answer.id, &std::pair<uint32_t, Done>::first);
            if (it == pending_.end()) continue;
            done = std::move(it->second);
            pending_.erase(it);  // before done runs: it may call again
        }
        done(answer);
    }
}

}  // namespace hotel::api
