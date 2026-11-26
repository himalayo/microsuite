#include "hotel/moderation/chatlog.hpp"

#include <algorithm>

#include "core/config.hpp"

namespace hotel {

namespace {

void keep(std::deque<ChatLine>& lines, const ChatLine& line) {
    if (core::CHATLOG_LINES == 0) return;
    if (lines.size() >= core::CHATLOG_LINES) lines.pop_front();
    lines.push_back(line);
}

}  // namespace

void ChatLogs::add(int64_t at_s, int32_t room_id, int32_t user_id, std::string_view message) {
    const ChatLine line{at_s, room_id, user_id, std::string(message)};
    keep(rooms_[room_id], line);
    keep(users_[user_id], line);
}

void ChatLogs::forget_room(int32_t room_id) {
    rooms_.erase(room_id);
    for (auto& [id, lines] : users_) std::erase_if(lines, [room_id](const ChatLine& l) { return l.room_id == room_id; });
}

void ChatLogs::forget_user(int32_t user_id) {
    users_.erase(user_id);
    for (auto& [id, lines] : rooms_) std::erase_if(lines, [user_id](const ChatLine& l) { return l.user_id == user_id; });
}

std::vector<const ChatLine*> ChatLogs::newest_first(const std::unordered_map<int32_t, Lines>& m, int32_t id) {
    std::vector<const ChatLine*> out;
    const auto it = m.find(id);
    if (it == m.end()) return out;
    out.reserve(it->second.size());
    for (auto l = it->second.rbegin(); l != it->second.rend(); ++l) out.push_back(&*l);
    return out;
}

}  // namespace hotel
