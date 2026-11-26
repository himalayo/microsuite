// The moderators' tickets: picking them up, releasing and closing them, changing their topic and reading the chat they are about,
// as Arcturus's ModToolPickTicketEvent and the rest. Only for staff who may moderate.
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "core/clock.hpp"
#include "hotel/forums/forum.hpp"
#include "hotel/groups/group.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/handlers.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/moderation/support.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

using namespace moderation;

namespace {

int64_t now_s() { return core::now_us() / core::US_PER_S; }

User* moderator(Connection& c) { return may_moderate(*c.user) ? c.user : nullptr; }

// At most this many ids of a list are read: Nitro sends the tickets selected.
constexpr int32_t MAX_IDS = 100;

}  // namespace

// Closes the ticket (Arcturus's closeTicketAs...): the reporter, when online, is told how (code: IssueCloseNotification's), the
// moderators see it closed, and it is gone. code < 0 tells the reporter nothing.
void close_ticket(Hotel& h, Ticket& t, int32_t code, std::string message) {
    t.state = TicketState::Closed;
    if (code >= 0)
        if (User* sender = h.users.find_by_id(t.sender_id); sender && sender->online())
            send_to(*sender, CodeMessageComposer{packets::out::ISSUE_CLOSE_NOTIFICATION, code, std::move(message)});
    tell_moderators(h, t, now_s());
    h.moderation.tickets.close(t.id);
}

// [int32 n][int32 id]...[bool retry][int32 retries][str message]. Arcturus reads the count as the first id's place and takes one
// ticket; each selected one is picked here. One already picked is shown again, with an alert; one gone, the alert alone.
bool on_pick_tickets(Hotel& h, Connection& c, Reader& r) {
    const int32_t n = r.i32();
    std::vector<int32_t> ids;
    for (int32_t i = 0; i < std::min(n, MAX_IDS) && r.ok(); i++) ids.push_back(r.i32());
    if (!r.ok()) return false;
    User* mod = moderator(c);
    if (!mod) return true;
    const int64_t now = now_s();
    for (const int32_t id : ids) {
        Ticket* t = h.moderation.tickets.find(id);
        if (t && t->state == TicketState::Picked) send(c, IssueInfoComposer{*t, now});
        if (!t || t->state == TicketState::Picked) {
            alert(*mod, std::string(PICK_FAILED));
            continue;
        }
        t->mod_id = mod->id;
        t->mod_name = mod->username();
        t->state = TicketState::Picked;
        h.moderation.tickets.changed(*t);
        tell_moderators(h, *t, now);
    }
    return true;
}

// [int32 n][int32 id]...: the moderator's own picked tickets open again.
bool on_release_tickets(Hotel& h, Connection& c, Reader& r) {
    const int32_t n = r.i32();
    std::vector<int32_t> ids;
    for (int32_t i = 0; i < std::min(n, MAX_IDS) && r.ok(); i++) ids.push_back(r.i32());
    if (!r.ok()) return false;
    User* mod = moderator(c);
    if (!mod) return true;
    const int64_t now = now_s();
    for (const int32_t id : ids) {
        Ticket* t = h.moderation.tickets.find(id);
        if (!t || t->mod_id != mod->id) continue;
        t->mod_id = 0;
        t->mod_name.clear();
        t->state = TicketState::Open;
        h.moderation.tickets.changed(*t);
        tell_moderators(h, *t, now);
    }
    return true;
}

// [int32 resolution][int32 n][int32 id]...: resolution 1 useless, 2 abusive, 3 handled, of the moderator's own picked tickets.
// Arcturus reads the count as an unknown and closes the first; each is closed here.
bool on_close_tickets(Hotel& h, Connection& c, Reader& r) {
    const int32_t resolution = r.i32();
    const int32_t n = r.i32();
    std::vector<int32_t> ids;
    for (int32_t i = 0; i < std::min(n, MAX_IDS) && r.ok(); i++) ids.push_back(r.i32());
    if (!r.ok()) return false;
    User* mod = moderator(c);
    if (!mod) return true;
    int32_t code = -1;
    switch (resolution) {
        case 1: code = CodeMessageComposer::USELESS; break;
        case 2: code = CodeMessageComposer::ABUSIVE; break;
        case 3: code = CodeMessageComposer::HANDLED; break;
        default: return true;
    }
    for (const int32_t id : ids)
        if (Ticket* t = h.moderation.tickets.find(id); t && t->mod_id == mod->id) close_ticket(h, *t, code, "");
    return true;
}

// [int32 ticket][int32][int32 topic]: the ticket filed under another topic, picked by anyone or not.
bool on_ticket_topic(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    r.i32();
    const int32_t topic = r.i32();
    if (!r.ok()) return false;
    Ticket* t = moderator(c) ? h.moderation.tickets.find(id) : nullptr;
    if (!t) return true;
    t->category = topic;
    h.moderation.tickets.changed(*t);
    tell_moderators(h, *t, now_s());
    return true;
}

// [int32 ticket][int32 n][int32 id]...[int32 topic]: the ticket closed with its topic's default sanction, which no topic of the data
// has. Arcturus reads the count where the topic is (so takes the topic only with no ids), and leaves the closed ticket among its
// own; it is gone here, and the reporter is not told, as there. Not the moderator's ticket: an alert.
bool on_close_ticket_default(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t n = r.i32();
    for (int32_t i = 0; i < std::min(n, MAX_IDS) && r.ok(); i++) r.i32();
    r.i32();
    if (!r.ok()) return false;
    User* mod = moderator(c);
    Ticket* t = mod ? h.moderation.tickets.find(id) : nullptr;
    if (!t) return true;
    if (t->mod_id != mod->id) {
        alert(*mod, std::string(NOT_TICKET_OWNER));
        return true;
    }
    close_ticket(h, *t, -1, "");
    return true;
}

// [int32 ticket]: the chat it is about, newest first. A room's chat for a report from a room; the two users' own lines for one from
// nowhere; for a messenger report the lines the reporter quoted (Arcturus reads its private chat log, which the hotel does not
// keep). Nothing at all when there is none, as Arcturus.
bool on_ticket_chatlog(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const Ticket* t = moderator(c) ? h.moderation.tickets.find(id) : nullptr;
    if (!t) return true;
    const auto shown_of = [&h](const ChatLine* l, std::vector<ShownLine>& out) {
        if (const User* u = h.users.find_by_id(l->user_id)) out.push_back({l->at_s, u->id, u->username(), l->message, false});
    };
    std::vector<ShownLine> lines;
    if (t->type == TicketType::Discussion) {
        // The thread's posts, the reported one marked: Arcturus's FORUM_THREAD (3) or FORUM_COMMENT (4) record.
        const ForumThread* thread = h.forums.find(t->thread_id);
        if (!thread) return true;
        for (const ForumPost& p : thread->posts)
            if (const User* u = h.users.find_by_id(p.user_id)) lines.push_back({p.created_s, u->id, u->username(), p.message, p.id == t->post_id});
        if (lines.empty()) return true;
        std::stable_sort(lines.begin(), lines.end(), [](const ShownLine& a, const ShownLine& b) { return a.at_s > b.at_s; });
        std::vector<ChatContext> context{{.key = "groupId", .number = t->group_id, .text = {}, .is_text = false},
                                         {.key = "threadId", .number = t->thread_id, .text = {}, .is_text = false}};
        if (t->post_id >= 0) context.push_back({.key = "messageId", .number = t->post_id, .text = {}, .is_text = false});
        send(c, CfhChatlogComposer{*t, int8_t(t->post_id >= 0 ? 4 : 3), std::move(context), std::move(lines)});
        return true;
    }
    if (t->type == TicketType::Im) {
        for (const TicketLine& l : t->chat) lines.push_back({0, l.user_id, l.username, l.message, false});
        if (lines.empty()) return true;
        send(c, CfhChatlogComposer{*t, 2, {{.key = "messageId", .number = t->sender_id, .text = {}, .is_text = false}}, std::move(lines)});
        return true;
    }
    if (t->room_id > 0) {
        for (const ChatLine* l : h.moderation.chat.of_room(t->room_id)) shown_of(l, lines);
    } else {
        for (const ChatLine* l : h.moderation.chat.of_user(t->reported_id)) shown_of(l, lines);
        for (const ChatLine* l : h.moderation.chat.of_user(t->sender_id)) shown_of(l, lines);
        std::stable_sort(lines.begin(), lines.end(), [](const ShownLine& a, const ShownLine& b) { return a.at_s > b.at_s; });
    }
    if (lines.empty()) return true;
    const Room* room = h.rooms.find_active(t->room_id);
    std::vector<ChatContext> context{{.key = "roomName", .text = room ? std::string_view{room->name} : std::string_view{}, .is_text = true},
                                     {.key = "roomId", .number = t->room_id, .text = {}, .is_text = false},
                                     {.key = "groupId", .number = room && room->group ? room->group->id : 0, .text = {}, .is_text = false}};
    send(c, CfhChatlogComposer{*t, 1, std::move(context), std::move(lines)});
    return true;
}

}  // namespace hotel
