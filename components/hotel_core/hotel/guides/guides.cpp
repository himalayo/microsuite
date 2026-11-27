#include "hotel/guides/guides.hpp"

#include <algorithm>
#include <string>
#include <string_view>

#include "core/clock.hpp"
#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/composers.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

namespace out = packets::out;

constexpr int64_t TOUR_KEPT_S = 300;   // an ended tour is forgotten after this (GuideManager.cleanup)
constexpr size_t WAITS_KEPT = 100;     // the waits the average is taken over
constexpr int32_t HELPER_PICKUP_S = 60;  // what a guide is shown as the time to take a request

int64_t now_s() { return core::now_us() / core::US_PER_S; }

// ---- composers ----

// [bool on duty][int32 guides][int32 helpers][int32 guardians]: Arcturus's GuideToolsComposer (it counts no guides).
class GuideToolsComposer : public Composer {
public:
    GuideToolsComposer(bool on_duty, const Guides& g) : Composer(out::GUIDE_TOOLS), on_duty_(on_duty), g_(g) {}
protected:
    void body(Writer& w) const override {
        w.boolean(on_duty_).i32(0).i32(int32_t(g_.helpers.size())).i32(int32_t(g_.guardians.size()));
    }
private:
    bool on_duty_;
    const Guides& g_;
};

// [bool to the guide][int32 type][str request][int32 seconds]: to the guide, the time to take it; to the requester, the average wait.
class GuideSessionAttachedComposer : public Composer {
public:
    GuideSessionAttachedComposer(const GuideTour& t, bool helper, int32_t seconds)
        : Composer(out::GUIDE_SESSION_ATTACHED), t_(t), helper_(helper), seconds_(seconds) {}
protected:
    void body(Writer& w) const override { w.boolean(helper_).i32(1).str(t_.request).i32(seconds_); }
private:
    const GuideTour& t_;
    bool helper_;
    int32_t seconds_;
};

// The requester's id, name and figure, then the guide's.
class GuideSessionStartedComposer : public Composer {
public:
    GuideSessionStartedComposer(const User& requester, const User& helper)
        : Composer(out::GUIDE_SESSION_STARTED), requester_(requester), helper_(helper) {}
protected:
    void body(Writer& w) const override {
        w.i32(requester_.id).str(requester_.username()).str(requester_.look());
        w.i32(helper_.id).str(helper_.username()).str(helper_.look());
    }
private:
    const User& requester_;
    const User& helper_;
};

// [str message][int32 sender]
class GuideSessionMessageComposer : public Composer {
public:
    GuideSessionMessageComposer(std::string_view message, int32_t sender)
        : Composer(out::GUIDE_SESSION_MESSAGE), message_(message), sender_(sender) {}
protected:
    void body(Writer& w) const override { w.str(message_).i32(sender_); }
private:
    std::string_view message_;
    int32_t sender_;
};

// [int32 room][str name]: GuideSessionInvitedToGuideRoom, the guide's room (0 and "" for none).
class InvitedToGuideRoomComposer : public Composer {
public:
    explicit InvitedToGuideRoomComposer(const Room* room) : Composer(out::GUIDE_SESSION_INVITED), room_(room) {}
protected:
    void body(Writer& w) const override { w.i32(room_ ? room_->id : 0).str(room_ ? std::string_view(room_->name) : ""); }
private:
    const Room* room_;
};

class CodeComposer : public Composer {
public:
    CodeComposer(uint16_t header, int32_t code) : Composer(header), code_(code) {}
protected:
    void body(Writer& w) const override { w.i32(code_); }
private:
    int32_t code_;
};

class BoolComposer : public Composer {
public:
    BoolComposer(uint16_t header, bool v) : Composer(header), v_(v) {}
protected:
    void body(Writer& w) const override { w.boolean(v_); }
private:
    bool v_;
};

constexpr int32_t HELP_CASE_CLOSED = 1;      // GuideSessionEndedComposer's
constexpr int32_t SOMETHING_WRONG_REQUEST = 0;  // GuideSessionErrorComposer's
constexpr int32_t NO_HELPERS_AVAILABLE = 1;
constexpr int32_t BULLY_RECEIVED = 0, BULLY_NO_CHAT = 2, BULLY_ALREADY_REPORTED = 3;  // BullyReportedMessageComposer's

void tell(Hotel& h, int32_t user_id, const Composer& p) {
    if (User* u = h.users.find_by_id(user_id); u && u->online()) send_to(*u, p);
}

void achieve(Hotel& h, int32_t user_id, std::string_view name) {
    if (User* u = h.users.find_by_id(user_id); u && u->online()) progress_achievement_named(h, *u, name, 1);
}

// ---- tours ----

void forget_old_tours(Guides& g) {
    const int64_t now = now_s();
    g.tours.remove_if([now](const GuideTour& t) { return t.ended && now - t.ended_s > TOUR_KEPT_S; });
}

// getGuideTourByNoob and getGuideTourByHabbo find ended tours too; getGuideTourByHelper does not.
GuideTour* tour_of_requester(Guides& g, int32_t id) {
    forget_old_tours(g);
    const auto it = std::ranges::find(g.tours, id, &GuideTour::requester_id);
    return it == g.tours.end() ? nullptr : &*it;
}

GuideTour* tour_of_helper(Guides& g, int32_t id) {
    const auto it = std::ranges::find_if(g.tours, [id](const GuideTour& t) { return !t.ended && t.helper_id == id; });
    return it == g.tours.end() ? nullptr : &*it;
}

GuideTour* tour_of(Guides& g, int32_t id) {
    forget_old_tours(g);
    const auto it = std::ranges::find_if(g.tours, [id](const GuideTour& t) { return t.requester_id == id || t.helper_id == id; });
    return it == g.tours.end() ? nullptr : &*it;
}

int32_t average_wait(const Guides& g) {
    if (g.waits.empty()) return 5;
    int64_t total = 0;
    for (int64_t w : g.waits) total += w;
    return int32_t(total / int64_t(g.waits.size()));
}

// GuideTour.end: the guide's and the requester's achievements.
void end_tour(Hotel& h, GuideTour& t) {
    t.ended = true;
    t.ended_s = now_s();
    if (t.helper_id) {
        achieve(h, t.helper_id, "GuideEnrollmentLifetime");
        achieve(h, t.helper_id, "GuideRequestHandler");
    }
    achieve(h, t.requester_id, "GuideRequester");
}

// endSession: both told it is closed, the guide free again and shown the tool.
void end_session(Hotel& h, GuideTour& t) {
    tell(h, t.requester_id, CodeComposer{out::GUIDE_SESSION_ENDED, HELP_CASE_CLOSED});
    end_tour(h, t);
    if (!t.helper_id) return;
    h.guides.helpers[t.helper_id] = false;
    tell(h, t.helper_id, CodeComposer{out::GUIDE_SESSION_ENDED, HELP_CASE_CLOSED});
    tell(h, t.helper_id, Composer{out::GUIDE_SESSION_DETACHED});
    tell(h, t.helper_id, GuideToolsComposer{true, h.guides});
}

// findHelper: the first free guide on duty who has not turned it down takes it; with none, it ends and the requester is told.
void find_helper(Hotel& h, GuideTour& t) {
    for (const auto& [id, busy] : h.guides.helpers) {
        if (busy || std::ranges::find(t.declined, id) != t.declined.end()) continue;
        t.helper_id = id;
        tell(h, id, GuideSessionAttachedComposer{t, true, HELPER_PICKUP_S});
        tell(h, t.requester_id, GuideSessionAttachedComposer{t, false, average_wait(h.guides)});
        return;
    }
    end_session(h, t);
    tell(h, t.requester_id, CodeComposer{out::GUIDE_SESSION_ERROR, NO_HELPERS_AVAILABLE});
}

// ---- handlers ----

// [bool on duty]([bool tours][bool helper requests][bool bully reports]): Arcturus's RequestGuideToolEvent.
bool on_duty(Hotel& h, Connection& c, Reader& r) {
    const bool on = r.boolean();
    User& u = *c.user;
    Guides& g = h.guides;
    if (on) {
        r.boolean();  // tour requests: nothing asks for them
        bool helping = r.boolean(), bullies = r.boolean();
        if (!r.ok()) return false;
        if (!allowed(u.rank().helper_use_guide_tool, false)) return true;
        helping = helping && allowed(u.rank().helper_give_guide_tours, false);
        bullies = bullies && allowed(u.rank().helper_judge_chat_reviews, false);
        if (helping) g.helpers[u.id] = false;
        if (bullies) g.guardians.insert(u.id);
    } else {
        if (!r.ok()) return false;
        if (!tour_of(g, u.id)) g.helpers.erase(u.id);  // one in a tour stays on duty, as Arcturus
        g.guardians.erase(u.id);
    }
    send(c, GuideToolsComposer{on, g});
    return true;
}

// [int32 type][str message]: Arcturus's RequestGuideAssistanceEvent.
bool on_request_help(Hotel& h, Connection& c, Reader& r) {
    r.i32();
    std::string message(r.str());
    if (!r.ok()) return false;
    User& u = *c.user;
    Guides& g = h.guides;
    if (tour_of(g, u.id)) return send(c, CodeComposer{out::GUIDE_SESSION_ERROR, SOMETHING_WRONG_REQUEST}), true;
    achieve(h, u.id, "GuideAdvertisementReader");
    GuideTour& t = g.tours.emplace_back(GuideTour{.requester_id = u.id, .request = std::move(message), .declined = {}, .requested_s = now_s()});
    find_helper(h, t);
    if (t.ended && !t.helper_id) g.tours.remove_if([&](const GuideTour& x) { return &x == &t; });  // never in activeTours
    return true;
}

// [bool accepted]: the guide takes the request or turns it down (another guide is looked for then).
bool on_guide_decides(Hotel& h, Connection& c, Reader& r) {
    User& u = *c.user;
    Guides& g = h.guides;
    GuideTour* t = tour_of_helper(g, u.id);
    if (!t) return true;
    const bool accepted = r.boolean();
    if (!r.ok()) return false;
    if (!accepted) {
        t->declined.push_back(u.id);
        t->helper_id = 0;
        send(c, CodeComposer{out::GUIDE_SESSION_ENDED, HELP_CASE_CLOSED});
        send(c, Composer{out::GUIDE_SESSION_DETACHED});
        find_helper(h, *t);
        return true;
    }
    User* requester = h.users.find_by_id(t->requester_id);
    if (!requester) return true;
    g.helpers[u.id] = true;
    const GuideSessionStartedComposer started{*requester, u};
    tell(h, t->requester_id, started);
    send(c, started);
    g.waits.push_back(now_s() - t->requested_s);
    if (g.waits.size() > WAITS_KEPT) g.waits.pop_front();
    return true;
}

// The requester gives up waiting (GuideCancelHelpRequestEvent), or either side ends it (GuideCloseHelpRequestEvent).
bool on_requester_cancels(Hotel& h, Connection& c, Reader&) {
    if (GuideTour* t = tour_of_requester(h.guides, c.user->id); t && !t->ended) end_session(h, *t);
    return true;
}

bool on_resolved(Hotel& h, Connection& c, Reader&) {
    if (GuideTour* t = tour_of(h.guides, c.user->id); t && !t->ended) end_session(h, *t);
    return true;
}

// [bool typing]: to the other side.
bool on_typing(Hotel& h, Connection& c, Reader& r) {
    const bool typing = r.boolean();
    if (!r.ok()) return false;
    GuideTour* t = tour_of(h.guides, c.user->id);
    if (!t) return true;
    tell(h, t->helper_id == c.user->id ? t->requester_id : t->helper_id, BoolComposer{out::GUIDE_SESSION_PARTNER_TYPING, typing});
    return true;
}

// [str message]: to both.
bool on_message(Hotel& h, Connection& c, Reader& r) {
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    GuideTour* t = tour_of(h.guides, c.user->id);
    if (!t) return true;
    const GuideSessionMessageComposer m{message, c.user->id};
    if (t->helper_id) tell(h, t->helper_id, m);
    tell(h, t->requester_id, m);
    return true;
}

// The guide asks which room the requester is in.
bool on_get_requester_room(Hotel& h, Connection& c, Reader&) {
    GuideTour* t = tour_of_helper(h.guides, c.user->id);
    if (!t) return true;
    const User* requester = h.users.find_by_id(t->requester_id);
    const Room* room = requester ? requester->room : nullptr;
    send(c, RoomIdComposer{out::GUIDE_SESSION_REQUESTER_ROOM, room ? room->id : 0});
    return true;
}

// The guide invites the requester to the guide's room: both are told it.
bool on_invite_requester(Hotel& h, Connection& c, Reader&) {
    GuideTour* t = tour_of_helper(h.guides, c.user->id);
    if (!t) return true;
    const InvitedToGuideRoomComposer invite{c.user->room};
    tell(h, t->requester_id, invite);
    send(c, invite);
    return true;
}

// [bool recommend]: the requester's feedback, which ends the tour for good.
bool on_feedback(Hotel& h, Connection& c, Reader& r) {
    const bool recommend = r.boolean();
    if (!r.ok()) return false;
    Guides& g = h.guides;
    GuideTour* t = tour_of_requester(g, c.user->id);
    if (!t) return true;
    if (recommend && t->helper_id) achieve(h, t->helper_id, "GuideRecommendation");
    send(c, Composer{out::GUIDE_SESSION_DETACHED});
    achieve(h, c.user->id, "GuideFeedbackGiver");
    g.tours.remove_if([t](const GuideTour& x) { return &x == t; });
    return true;
}

// [str message]: the other side reported to the moderators (a guide system ticket); both are told the session is over. The tour
// goes: Arcturus keeps it, its guide busy, with nothing left to end it.
bool on_report(Hotel& h, Connection& c, Reader& r) {
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    User& u = *c.user;
    Guides& g = h.guides;
    GuideTour* t = tour_of(g, u.id);
    if (!t) return true;
    const int32_t reported_id = t->helper_id == u.id ? t->requester_id : t->helper_id;
    User* reported = h.users.find_by_id(reported_id);
    if (!reported) return true;
    const int64_t now = now_s();
    if (Ticket* ticket = h.moderation.tickets.create(now)) {
        ticket->type = TicketType::GuideSystem;
        ticket->sender_id = u.id;
        ticket->sender_name = u.username();
        ticket->reported_id = reported->id;
        ticket->reported_name = reported->username();
        ticket->message = std::string(message);
        h.moderation.tickets.changed(*ticket);
        tell_moderators(h, *ticket, now);
    }
    send(c, CodeMessageComposer{out::CALL_FOR_HELP_RESULT, CodeMessageComposer::REPORT_RECEIVED, std::string(message)});
    for (User* x : {&u, reported}) {
        if (!x->online()) continue;
        send_to(*x, Composer{out::GUIDE_SESSION_DETACHED});
        send_to(*x, CodeComposer{out::GUIDE_SESSION_ENDED, HELP_CASE_CLOSED});
    }
    if (t->helper_id) g.helpers[t->helper_id] = false;
    g.tours.remove_if([t](const GuideTour& x) { return &x == t; });
    return true;
}

// [int32 user][int32 room]: a bully reported (ReportBullyEvent): see hotel/guides/guides.hpp.
bool on_report_bully(Hotel& h, Connection& c, Reader& r) {
    User& u = *c.user;
    if (mute_left(u) == 0) return send(c, CallForHelpDisabledComposer{}), true;
    const int32_t user_id = r.i32(), room_id = r.i32();
    if (!r.ok()) return false;
    if (user_id == u.id) return true;
    Room* room = h.rooms.find_active(room_id);
    User* bully = room ? h.users.find_by_id(user_id) : nullptr;
    if (!bully || bully->room != room) return true;
    const bool reported = std::ranges::any_of(h.moderation.tickets.all(), [&](const Ticket& t) {
        return t.type == TicketType::Guardian && t.reported_id == bully->id && t.state != TicketState::Closed;
    });
    if (reported) return send(c, CodeComposer{out::BULLY_REPORTED, BULLY_ALREADY_REPORTED}), true;
    if (h.moderation.chat.of_room(room_id).empty()) return send(c, CodeComposer{out::BULLY_REPORTED, BULLY_NO_CHAT}), true;
    const int64_t now = now_s();
    if (Ticket* ticket = h.moderation.tickets.create(now)) {
        ticket->type = TicketType::Guardian;
        ticket->sender_id = u.id;
        ticket->sender_name = u.username();
        ticket->reported_id = bully->id;
        ticket->reported_name = bully->username();
        ticket->room_id = room_id;
        h.moderation.tickets.changed(*ticket);
        tell_moderators(h, *ticket, now);
    }
    send(c, CodeComposer{out::BULLY_REPORTED, BULLY_RECEIVED});
    return true;
}

// The guardians' side of a chat review: with no reviews kept, there is never one to take, vote on or leave.
bool on_guardian_nothing(Hotel&, Connection&, Reader&) { return true; }

// [int32 user]: an ambassador alerts someone in their room (Arcturus's AmbassadorAlertCommandEvent).
bool on_ambassador_alert(Hotel& h, Connection& c, Reader& r) {
    User& u = *c.user;
    if (!allowed(u.rank().ambassador, false)) return true;  // Arcturus reports a scripter
    const int32_t user_id = r.i32();
    if (!r.ok()) return false;
    User* target = u.room ? h.users.find_by_id(user_id) : nullptr;
    if (!target || target->room != u.room || !target->online()) return true;
    send_to(*target, BubbleAlertComposer{"ambassador.alert.warning", ""});
    return true;
}

// [str username]: an ambassador goes to the room someone is in (AmbassadorVisitCommandEvent).
bool on_ambassador_visit(Hotel& h, Connection& c, Reader& r) {
    if (!allowed(c.user->rank().ambassador, false)) return true;
    const std::string_view name = r.str();
    if (!r.ok()) return false;
    const User* target = h.users.find_by_username(name);
    if (target && target->online() && target->room) send(c, RoomIdComposer{out::ROOM_FORWARD, target->room->id});
    return true;
}

// Logging out ends one's tour, and takes one off duty (GuideManager.userLogsOut).
void logged_out(Hotel& h, const UserLoggedOut& e) {
    Guides& g = h.guides;
    if (GuideTour* t = tour_of(g, e.user.id); t && !t->ended) end_session(h, *t);
    g.helpers.erase(e.user.id);
    g.guardians.erase(e.user.id);
}

}  // namespace

void listen_guides(Hotel& h) { h.events.listen<UserLoggedOut>(logged_out); }

void route_guides(Router& router) {
    namespace in = packets::in;
    router.add(in::GUIDE_ON_DUTY, on_duty);
    router.add(in::GUIDE_REQUEST_HELP, on_request_help);
    router.add(in::GUIDE_DECIDES, on_guide_decides);
    router.add(in::GUIDE_REQUESTER_CANCELS, on_requester_cancels);
    router.add(in::GUIDE_RESOLVED, on_resolved);
    router.add(in::GUIDE_TYPING, on_typing);
    router.add(in::GUIDE_MESSAGE, on_message);
    router.add(in::GUIDE_GET_REQUESTER_ROOM, on_get_requester_room);
    router.add(in::GUIDE_INVITE_REQUESTER, on_invite_requester);
    router.add(in::GUIDE_FEEDBACK, on_feedback);
    router.add(in::GUIDE_REPORT, on_report);
    router.add(in::REPORT_BULLY, on_report_bully);
    router.add(in::GUARDIAN_ACCEPT, on_guardian_nothing);
    router.add(in::GUARDIAN_VOTE, on_guardian_nothing);
    router.add(in::GUARDIAN_DETACHED, on_guardian_nothing);
    router.add(in::AMBASSADOR_ALERT, on_ambassador_alert);
    router.add(in::AMBASSADOR_VISIT, on_ambassador_visit);
}

}  // namespace hotel
