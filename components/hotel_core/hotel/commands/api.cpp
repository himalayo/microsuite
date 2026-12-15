#include "hotel/commands/api.hpp"

#include <algorithm>
#include <utility>

#include "hotel/common/permissions.hpp"
#include "hotel/common/text.hpp"
#include "hotel/groups/membership.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/api.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel::commands_api {

namespace {

constexpr int32_t BUBBLE_ALERT = 1;  // Arcturus's RoomChatMessageBubbles.ALERT

hotel_api_Answer answer_of(const hotel_commands_Answer& commands) {
    hotel_api_Answer a = hotel_api_Answer_init_zero;
    a.which_module = hotel_api_Answer_commands_tag;
    a.module.commands = commands;
    return a;
}

const Command* find(const State& s, std::string_view key) {
    for (const Command& c : s.commands)
        for (const std::string& k : c.keys)
            if (text::iequals(k, key)) return &c;
    return nullptr;
}

// Who may use the command, by rank: the hotel's own column for its permission, or what the client said for one the hotel does not
// have; '1' for every rank when it needs none.
std::string_view ranks_of(const Command& c) {
    if (c.permission.empty()) return "1111111";
    if (const CommandAccess* a = find_command_access(c.permission)) return a->ranks;
    return c.default_ranks;
}

char access_of(const Command& c, int32_t rank) {
    const std::string_view ranks = ranks_of(c);
    return rank >= 1 && size_t(rank) <= ranks.size() ? ranks[size_t(rank) - 1] : '0';
}

// Arcturus's handleCommand: hasPermission(permission, the room's rights || acc_placefurni || the room's group's rights) for a '2'.
bool may_use(const Command& c, const User& u, const Room& room) {
    const char access = access_of(c, u.rank().id);
    if (access == '1') return true;
    if (access != '2') return false;
    return has_rights(room, u) || (room.group && group_rights_level(*room.group, u.id) >= 2) || u.rank().place_furni == Access::Yes;
}

void register_command(Hotel& h, const api::Reply& reply, const hotel_commands_Register& r) {
    Command c{reply.client(), {}, r.permission ? r.permission : "", r.default_ranks ? r.default_ranks : ""};
    for (pb_size_t i = 0; i < r.keys_count; i++)
        if (r.keys[i] && *r.keys[i] && r.keys[i][0] != ' ') c.keys.emplace_back(r.keys[i]);
    if (c.keys.empty() || c.keys.size() != r.keys_count) return reply.status(hotel_api_Status_BAD_REQUEST);
    for (const std::string& k : c.keys)
        if (find(h.commands_api, k)) return reply.status(hotel_api_Status_REFUSED);  // another command's key
    h.commands_api.commands.push_back(std::move(c));
    reply.status(hotel_api_Status_OK);
}

// Arcturus's CommandsCommand lists, by rank alone, those with a permission the rank has at all.
void available(Hotel& h, const api::Reply& reply, const hotel_commands_Available& r) {
    const User* u = h.users.find_by_id(r.user_id);
    if (!u) return reply.status(hotel_api_Status_NOT_FOUND);
    std::vector<const Command*> mine;
    for (const Command& c : h.commands_api.commands)
        if (!c.permission.empty() && access_of(c, u->rank().id) != '0') mine.push_back(&c);
    std::vector<std::vector<char*>> keys(mine.size());
    std::vector<hotel_commands_Command> list(mine.size());
    for (size_t i = 0; i < mine.size(); i++) {
        for (const std::string& k : mine[i]->keys) keys[i].push_back(const_cast<char*>(k.c_str()));
        list[i] = {.permission = const_cast<char*>(mine[i]->permission.c_str()), .keys_count = pb_size_t(keys[i].size()),
                   .keys = keys[i].data()};
    }
    hotel_commands_Answer a = hotel_commands_Answer_init_zero;
    a.which_result = hotel_commands_Answer_commands_tag;
    a.result.commands = {.commands_count = pb_size_t(list.size()), .commands = list.data()};
    reply(answer_of(a));
}

void outcome(Hotel& h, const api::Reply& reply, const hotel_commands_Outcome& r) {
    if (r.kind == hotel_commands_Outcome_Kind_REPLY) {
        // Whispered first, as Arcturus's handler whispers before it returns; only to a line the client holds.
        const auto& held = h.rooms_api.held;
        const auto it = std::ranges::find_if(held, [&](const rooms_api::HeldLine& l) {
            return l.id == r.line_id && l.client == reply.client() && l.verdict == rooms_api::HeldLine::Verdict::Waiting;
        });
        if (it != held.end())
            if (User* u = h.users.find_by_id(it->user_id); u && u->room)
                if (const RoomUnit* unit = u->room->unit_of(*u))
                    send_to(*u, RoomChatComposer{packets::out::ROOM_USER_WHISPER, unit->id, r.reply ? r.reply : "", 0, BUBBLE_ALERT});
    }
    const bool taken = r.kind != hotel_commands_Outcome_Kind_SAID;
    reply.status(rooms_api::give(h, reply.client(), r.line_id, taken) ? hotel_api_Status_OK : hotel_api_Status_NOT_FOUND);
}

}  // namespace

std::vector<std::string> java_split(std::string_view line, size_t max_words) {
    std::vector<std::string> out;
    for (size_t at = 0; out.size() < max_words;) {
        const size_t space = line.find(' ', at);
        out.emplace_back(line.substr(at, space == std::string_view::npos ? std::string_view::npos : space - at));
        if (space == std::string_view::npos) break;
        at = space + 1;
    }
    const size_t n = out.size();
    while (out.size() > 1 && out.back().empty()) out.pop_back();
    if (out.size() == 1 && out[0].empty() && n > 1) out.clear();  // Java: " ".split(" ") is empty; "".split(" ") is [""]
    return out;
}

bool dispatch(Hotel& h, Room& room, RoomUnit& unit, std::string_view said, const std::string& message, int32_t emotion, int32_t bubble,
              bool shout) {
    if (!unit.user || !said.starts_with(':')) return false;
    std::vector<std::string> words = java_split(said.substr(1));
    const Command* c = words.empty() ? nullptr : find(h.commands_api, words[0]);
    if (!c || !may_use(*c, *unit.user, room)) return false;
    const api::ClientId client = c->client;
    const User& u = *unit.user;
    const uint32_t line_id = rooms_api::hold(h, room, unit, client, message, emotion, bubble, shout);
    send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_TYPING, unit.id, 0});
    std::vector<char*> word_ptrs;
    for (std::string& w : words) word_ptrs.push_back(w.data());
    hotel_api_Event e = hotel_api_Event_init_zero;
    e.which_module = hotel_api_Event_commands_tag;
    e.module.commands.which_event = hotel_commands_Event_invoked_tag;
    e.module.commands.event.invoked = {.line_id = line_id, .user_id = u.id, .room_id = room.id, .rank = u.rank().id,
                                       .words_count = pb_size_t(word_ptrs.size()), .words = word_ptrs.data()};
    h.api.send(client, e);
    return true;
}

void serve(Hotel& h, const api::Reply& reply, const hotel_commands_Request& request) {
    switch (request.which_call) {
        case hotel_commands_Request_register_command_tag: return register_command(h, reply, request.call.register_command);
        case hotel_commands_Request_available_tag: return available(h, reply, request.call.available);
        case hotel_commands_Request_outcome_tag: return outcome(h, reply, request.call.outcome);
        default: return reply.status(hotel_api_Status_BAD_REQUEST);
    }
}

void listen(Hotel& h) {
    // A client gone: its commands are no longer (the lines it held are said by the rooms module).
    h.api.on_disconnect([&h](api::ClientId id) { std::erase_if(h.commands_api.commands, [id](const Command& c) { return c.client == id; }); });
}

}  // namespace hotel::commands_api
