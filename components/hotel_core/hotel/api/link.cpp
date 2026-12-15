#include "hotel/api/link.hpp"

#include <utility>

namespace hotel::api {

bool Link::to_client(Message message) {
    bool wake;
    {
        std::lock_guard lock(mutex_);
        if (closed_ || to_client_.size() >= MAX_QUEUED) return false;
        wake = to_client_.empty();
        to_client_.push_back(std::move(message));
    }
    if (wake) {
        for_client_.notify_one();
        if (wake_client_) wake_client_();
    }
    return true;
}

std::vector<Bytes> Link::for_hotel(size_t most, bool& more) {
    std::vector<Bytes> out;
    std::lock_guard lock(mutex_);
    while (!to_hotel_.empty() && out.size() < most) {
        out.push_back(std::move(to_hotel_.front()));
        to_hotel_.pop_front();
    }
    more = !to_hotel_.empty();
    hotel_woken_ = more;  // nothing left: the next message wakes the hotel again
    return out;
}

bool Link::to_hotel(Bytes message) {
    bool wake;
    {
        std::lock_guard lock(mutex_);
        if (closed_ || to_hotel_.size() >= MAX_QUEUED) return false;
        to_hotel_.push_back(std::move(message));
        wake = !hotel_woken_;
        hotel_woken_ = true;
    }
    if (wake && wake_hotel_) wake_hotel_();
    return true;
}

std::deque<Message> Link::for_client() {
    std::lock_guard lock(mutex_);
    return std::exchange(to_client_, {});
}

bool Link::wait_for_client() {
    std::unique_lock lock(mutex_);
    for_client_.wait(lock, [this] { return closed_ || !to_client_.empty(); });
    return !closed_;
}

void Link::close() {
    {
        std::lock_guard lock(mutex_);
        closed_ = true;
        to_client_.clear();
        to_hotel_.clear();
    }
    for_client_.notify_all();
}

bool Link::closed() const {
    std::lock_guard lock(mutex_);
    return closed_;
}

bool Link::hotel_woken() const {
    std::lock_guard lock(mutex_);
    return hotel_woken_;
}

}  // namespace hotel::api
