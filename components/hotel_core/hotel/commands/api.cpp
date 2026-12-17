#include "hotel/commands/api.hpp"

#include <algorithm>
#include <utility>

#include "hotel/common/permissions.hpp"
#include "hotel/common/text.hpp"
#include "hotel/groups/group.hpp"
#include "hotel/groups/membership.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel::commands_api {

namespace msg = api::commands;

namespace {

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
    const bool group_rights = room.group && group_rights_level(*group_of(room.group), u.id) >= 2;
    return has_rights(room, u) || group_rights || u.rank().place_furni == Access::Yes;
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

core::Reply dispatch(Hotel& h, RoomChatLine& line, core::Ticket ticket) {
    const Speaker s = speaker_of(h, line);
    if (!s.unit || !line.said.starts_with(':')) return core::Reply::now();
    std::vector<std::string> words = java_split(std::string_view(line.said).substr(1));
    const Command* c = words.empty() ? nullptr : find(h.commands_api, words[0]);
    if (!c || !may_use(*c, *s.user, *s.room)) return core::Reply::now();
    const api::ClientId client = c->client;
    // The step's notice: Arcturus tells the room the user stopped typing before a command runs, whatever comes of it.
    send_room(*s.room, RoomUnitValueComposer{packets::out::ROOM_USER_TYPING, s.unit->id, 0});
    msg::send(h.api, client,
              msg::Invoked{.line_id = uint32_t(ticket), .user_id = s.user->id, .room_id = s.room->id, .rank = s.user->rank().id, .words = std::move(words)});
    return core::Reply::later(client);
}

void register_command(Hotel& h, const msg::Register& r, api::Answer<msg::Done> answer) {
    Command c{answer.client(), {}, r.permission, r.default_ranks};
    for (const std::string& k : r.keys) {
        if (k.empty() || k[0] == ' ') return answer.status(api::Status::BAD_REQUEST);
        c.keys.push_back(k);
    }
    if (c.keys.empty()) return answer.status(api::Status::BAD_REQUEST);
    for (const std::string& k : c.keys)
        if (find(h.commands_api, k)) return answer.status(api::Status::REFUSED);  // another command's key
    h.commands_api.commands.push_back(std::move(c));
    answer({});
}

// Arcturus's CommandsCommand lists, by rank alone, those with a permission the rank has at all.
void available(Hotel& h, const msg::Available& r, api::Answer<msg::Commands> answer) {
    const User* u = h.users.find_by_id(r.user_id);
    if (!u) return answer.status(api::Status::NOT_FOUND);
    msg::Commands listed;
    for (const Command& c : h.commands_api.commands)
        if (!c.permission.empty() && access_of(c, u->rank().id) != '0') listed.commands.push_back({.permission = c.permission, .keys = c.keys});
    answer(listed);
}

void outcome(Hotel& h, const msg::Outcome& r, api::Answer<msg::Done> answer) {
    // Taken (with a reply, whispered to the user as the line is committed) or said after all: a CLAIM, or a CONTINUE.
    const bool taken = r.kind != msg::Outcome::Kind::SAID;
    const core::Answer a = taken ? core::Answer{core::Verdict::Claim, ChatSequence::COMMAND} : core::Answer{};
    ChatSequences::Modify reply;
    if (r.kind == msg::Outcome::Kind::REPLY) reply = [&r](RoomChatLine& line) { line.reply = r.reply; };
    if (h.rooms.chat.answer(r.line_id, answer.client(), a, reply)) answer({});
    else answer.status(api::Status::NOT_FOUND);
}


void listen(Hotel& h) {
    // A client gone: its commands are no longer, and the lines it held are said (as if given back).
    h.api.on_disconnect([&h](api::ClientId id) {
        std::erase_if(h.commands_api.commands, [id](const Command& c) { return c.client == id; });
        h.rooms.chat.forget(id);
    });
    // rooms.Chat's Claiming step, first: a command line the user may use is its client's.
    h.rooms.chat.join(ChatSequence::Step::Claiming, dispatch);
}

}  // namespace hotel::commands_api
