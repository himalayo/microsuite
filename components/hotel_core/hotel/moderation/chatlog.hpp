// Room chat as the mod tool reads it (Arcturus's chatlogs_room): the last core::CHATLOG_LINES lines said in each room and by each
// user, newest last, from ChatSaid (hotel/rooms/sequences.hpp). In RAM only: a restart forgets it, where Arcturus's database keeps it.
// Arcturus writes its log every 30 seconds or so; this has a line as soon as it is said.
#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace hotel {

struct ChatLine {
    int64_t at_s = 0;
    int32_t room_id = 0;
    int32_t user_id = 0;  // who said it; their name is looked up when shown, as Arcturus joins its users table
    std::string message;
};

class ChatLogs {
public:
    void add(int64_t at_s, int32_t room_id, int32_t user_id, std::string_view message);
    // The room's or the user's lines, newest first.
    std::vector<const ChatLine*> of_room(int32_t room_id) const { return newest_first(rooms_, room_id); }
    std::vector<const ChatLine*> of_user(int32_t user_id) const { return newest_first(users_, user_id); }
    // A removed room's or user's lines go: Arcturus's queries join rooms and users, so they would not show.
    void forget_room(int32_t room_id);
    void forget_user(int32_t user_id);

private:
    using Lines = std::deque<ChatLine>;
    static std::vector<const ChatLine*> newest_first(const std::unordered_map<int32_t, Lines>& m, int32_t id);
    std::unordered_map<int32_t, Lines> rooms_, users_;
};

}  // namespace hotel
