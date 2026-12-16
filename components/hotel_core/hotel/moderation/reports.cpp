// Users calling for help (Arcturus's ReportEvent and ReportFriendPrivateChatEvent), and what they ask of it: their open calls, the
// guide reporting status, their sanction status.
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/clock.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/handlers.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/moderation/support.hpp"
#include "hotel/forums/forum.hpp"
#include "hotel/moderation/user.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/cfh.hpp"
#include "hotel/users/ignoring.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

using namespace moderation;

namespace {

int64_t now_s() { return core::now_us() / core::US_PER_S; }

// The user's open (not yet picked) calls for help.
std::vector<const Ticket*> open_calls_of(Hotel& h, const User& u) {
    std::vector<const Ticket*> out;
    for (const Ticket& t : h.moderation.tickets.all())
        if (t.sender_id == u.id && t.state == TicketState::Open) out.push_back(&t);
    return out;
}

// A new ticket from u, or nullptr when the hotel holds as many as it may (the report is dropped then, unanswered).
Ticket* new_ticket(Hotel& h, User& u, TicketType type, int32_t topic, std::string_view message, int64_t now) {
    Ticket* t = h.moderation.tickets.create(now);
    if (!t) return nullptr;
    t->type = type;
    t->category = topic;
    t->sender_id = u.id;
    t->sender_name = u.username();
    t->message = std::string(message);
    moderation_of(u).calls_for_help++;
    u.mark_saved();
    return t;
}

}  // namespace

// [str message][int32 topic][int32 user][int32 room][int32 n][(int32 user, str message)...]: a report on someone online (user), or
// on a room (user -1, the room's owner reported). Muted users may not, and one with a call still open is shown their open calls
// instead. The reporter is told it was received, with the topic's reply (for a room, their own message, as Arcturus). The quoted
// lines are not kept: Arcturus reads none of them.
bool on_call_for_help(Hotel& h, Connection& c, Reader& r) {
    const std::string_view message = r.str();
    const int32_t topic = r.i32();
    const int32_t reported_id = r.i32();
    const int32_t room_id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (mute_left(u) > 0) {
        send(c, CallForHelpDisabledComposer{});
        return true;
    }
    if (auto open = open_calls_of(h, u); !open.empty()) {
        send(c, PendingCallsComposer{std::move(open)});
        return true;
    }
    const cfh::Topic* t = cfh::find_topic(topic);
    const int64_t now = now_s();
    Ticket* ticket = nullptr;
    std::string reply;
    if (reported_id != -1) {
        // Arcturus takes reports only about someone online; the guardians' topic goes to them only while there are any, never here.
        User* reported = h.users.find_by_id(reported_id);
        if (!reported || !reported->online()) return true;
        ticket = new_ticket(h, u, TicketType::Normal, topic, message, now);
        if (!ticket) return true;
        ticket->reported_id = reported->id;
        ticket->reported_name = reported->username();
        reply = t ? std::string(t->reply) : std::string();
    } else {
        const Room* room = h.rooms.find_active(room_id);
        ticket = new_ticket(h, u, TicketType::Room, topic, message, now);
        if (!ticket) return true;
        ticket->reported_id = room ? room->owner_id : 0;
        ticket->reported_name = room ? room->owner_name : std::string();
        reply = std::string(message);
    }
    ticket->room_id = room_id;
    if (t && t->action != cfh::Action::Mods) ticket->self_handled_at_s = now + SELF_HANDLED_AFTER_S;
    h.moderation.tickets.changed(*ticket);
    tell_moderators(h, *ticket, now);
    send(c, CodeMessageComposer{packets::out::CALL_FOR_HELP_RESULT, CodeMessageComposer::REPORT_RECEIVED, std::move(reply)});
    return true;
}

// [str message][int32 topic][int32 user][int32 n][(int32 user, str message)...]: a report on someone from the messenger, with the
// lines the reporter picked, which the ticket keeps. Nobody is told it was received. Arcturus reads each line as three fields, where
// Nitro sends two; the lines are read as Nitro sends them.
bool on_call_for_help_from_im(Hotel& h, Connection& c, Reader& r) {
    const std::string_view message = r.str();
    const int32_t topic = r.i32();
    const int32_t reported_id = r.i32();
    const int32_t n = r.i32();
    std::vector<TicketLine> lines;
    for (int32_t i = 0; i < std::min<int32_t>(n, 50) && r.ok(); i++) {
        TicketLine l;
        l.user_id = r.i32();
        l.message = std::string(r.str());
        lines.push_back(std::move(l));
    }
    if (!r.ok()) return false;
    User& u = *c.user;
    if (mute_left(u) > 0) {
        send(c, CallForHelpDisabledComposer{});
        return true;
    }
    const User* reported = h.users.find_by_id(reported_id);
    if (!reported) return true;
    const int64_t now = now_s();
    Ticket* ticket = new_ticket(h, u, TicketType::Im, topic, message, now);
    if (!ticket) return true;
    ticket->reported_id = reported->id;
    ticket->reported_name = reported->username();
    for (TicketLine& l : lines) l.username = l.user_id == reported->id ? reported->username() : u.username();
    ticket->chat = std::move(lines);
    h.moderation.tickets.changed(*ticket);
    tell_moderators(h, *ticket, now);
    return true;
}

namespace {

// A report on a forum thread (post_id -1) or one of its posts, about whoever started the thread, as Arcturus's ReportThreadEvent
// and ReportCommentEvent: on a topic there is, of a thread there is. Taken whether or not the reporter has another open, and told
// it was received with their own message.
void report_forum(Hotel& h, Connection& c, int32_t group_id, int32_t thread_id, int32_t post_id, int32_t topic,
                  std::string_view message) {
    if (!cfh::find_topic(topic)) return;
    const ForumThread* thread = h.forums.find(thread_id);
    if (!thread) return;
    const int64_t now = now_s();
    Ticket* t = new_ticket(h, *c.user, TicketType::Discussion, topic, message, now);
    if (!t) return;
    t->reported_id = thread->opener_id;
    if (const User* opener = h.users.find_by_id(thread->opener_id)) t->reported_name = opener->username();
    t->group_id = group_id;
    t->thread_id = thread_id;
    t->post_id = post_id;
    h.moderation.tickets.changed(*t);
    send(c, CodeMessageComposer{packets::out::CALL_FOR_HELP_RESULT, CodeMessageComposer::REPORT_RECEIVED, std::string(message)});
    tell_moderators(h, *t, now);
}

}  // namespace

// [int32 group][int32 thread][int32 topic][str message]
bool on_call_for_help_from_forum_thread(Hotel& h, Connection& c, Reader& r) {
    const int32_t group_id = r.i32();
    const int32_t thread_id = r.i32();
    const int32_t topic = r.i32();
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    report_forum(h, c, group_id, thread_id, -1, topic, message);
    return true;
}

// [int32 group][int32 thread][int32 post][int32 topic][str message]
bool on_call_for_help_from_forum_post(Hotel& h, Connection& c, Reader& r) {
    const int32_t group_id = r.i32();
    const int32_t thread_id = r.i32();
    const int32_t post_id = r.i32();
    const int32_t topic = r.i32();
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    report_forum(h, c, group_id, thread_id, post_id, topic, message);
    return true;
}

bool on_pending_calls_for_help(Hotel& h, Connection& c, Reader&) {
    send(c, PendingCallsComposer{open_calls_of(h, *c.user)});
    return true;
}

// The hotel has no guardians: a bully may always be reported.
bool on_guide_reporting_status(Hotel&, Connection& c, Reader&) {
    send(c, GuideReportingStatusComposer{});
    return true;
}

bool on_sanction_status(Hotel&, Connection& c, Reader&) {
    send(c, SanctionStatusComposer{shown_sanction(*c.user, now_s())});
    return true;
}

// A report on a topic not for the moderators, still open when its time comes, handles itself: the reporter ignores who they reported
// (on the auto-ignore topics, when the reported user is online), is sent the topic's reply, and the ticket is closed.
void self_handle_tickets(Hotel& h, int64_t now) {
    std::vector<int32_t> due;
    for (const Ticket& t : h.moderation.tickets.all())
        if (t.self_handled_at_s > 0 && t.self_handled_at_s <= now) due.push_back(t.id);
    for (const int32_t id : due) {
        Ticket* t = h.moderation.tickets.find(id);
        if (!t) continue;
        t->self_handled_at_s = 0;
        if (t->state != TicketState::Open) continue;
        const cfh::Topic* topic = cfh::find_topic(t->category);
        User* sender = h.users.find_by_id(t->sender_id);
        if (sender && sender->online() && topic) {
            if (topic->action == cfh::Action::AutoIgnore)
                if (User* reported = h.users.find_by_id(t->reported_id); reported && reported->online() && reported != sender)
                    ignore_user(h, *sender, *reported);
            send_to(*sender, CodeMessageComposer{packets::out::ISSUE_CLOSE_NOTIFICATION, CodeMessageComposer::HANDLED, std::string(topic->reply)});
        }
        close_ticket(h, *t, -1, "");
    }
}

}  // namespace hotel
