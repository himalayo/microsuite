// Outgoing packets of the mod tool and of calling for help, as Arcturus's modtool composers write them, up to what Nitro reads.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hotel/common/dates.hpp"
#include "hotel/moderation/tickets.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"

namespace hotel {

// A ticket as IssueInfo and ModeratorInit list it (Arcturus's ModToolIssue.serialize). Its age is in seconds, which Nitro takes
// for milliseconds. The lines an IM report quoted go where Nitro reads pattern matches: the line, 0 and its length.
inline void write_ticket(Writer& w, const Ticket& t, int64_t now_s) {
    w.i32(t.id).i32(int32_t(t.state)).i32(int32_t(t.type)).i32(t.category).i32(int32_t(now_s - t.created_s)).i32(0).i32(1);
    w.i32(t.sender_id).str(t.sender_name).i32(t.reported_id).str(t.reported_name).i32(t.mod_id).str(t.mod_name).str(t.message);
    w.i32(0).i32(int32_t(t.chat.size()));
    for (const TicketLine& l : t.chat) w.str(l.message).i32(0).i32(int32_t(l.message.size()));
}

// What a moderator's tool may do (ModeratorInit's flags), from their rank.
struct ModToolPermissions {
    bool tickets = false, user_logs = false, user_alert = false, user_kick = false, user_ban = false, room_info = false, room_logs = false;
};

// ModeratorInit (Arcturus's ModToolComposer): the open tickets (for those who see the queue), the message templates, the issue
// categories and what the tool may do.
class ModeratorInitComposer : public Composer {
public:
    ModeratorInitComposer(std::vector<const Ticket*> tickets, ModToolPermissions can, std::span<const std::string_view> user_presets,
                          std::span<const std::string_view> categories, std::span<const std::string_view> room_presets, int64_t now_s)
        : Composer(packets::out::MODERATOR_INIT),
          tickets_(std::move(tickets)),
          can_(can),
          user_presets_(user_presets),
          categories_(categories),
          room_presets_(room_presets),
          now_s_(now_s) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(tickets_.size()));
        for (const Ticket* t : tickets_) write_ticket(w, *t, now_s_);
        w.i32(int32_t(user_presets_.size()));
        for (std::string_view p : user_presets_) w.str(p);
        w.i32(int32_t(categories_.size()));
        for (std::string_view c : categories_) w.str(c);
        w.boolean(can_.tickets).boolean(can_.user_logs).boolean(can_.user_alert).boolean(can_.user_kick).boolean(can_.user_ban);
        w.boolean(can_.room_info).boolean(can_.room_logs);
        w.i32(int32_t(room_presets_.size()));
        for (std::string_view p : room_presets_) w.str(p);
    }

private:
    std::vector<const Ticket*> tickets_;
    ModToolPermissions can_;
    std::span<const std::string_view> user_presets_, categories_, room_presets_;
    int64_t now_s_;
};

// IssueInfo (Arcturus's ModToolIssueInfoComposer): a ticket made, picked, released or closed.
class IssueInfoComposer : public Composer {
public:
    IssueInfoComposer(const Ticket& t, int64_t now_s) : Composer(packets::out::ISSUE_INFO), t_(t), now_s_(now_s) {}

protected:
    void body(Writer& w) const override { write_ticket(w, t_, now_s_); }

private:
    const Ticket& t_;
    int64_t now_s_;
};

// A user as the mod tool's user info shows them.
struct ModeratedUser {
    int32_t id = 0;
    std::string_view username, look;
    int32_t minutes_registered = 0, minutes_since_login = 0;
    bool online = false;
    int32_t calls_for_help = 0, bans = 0;
    std::string rank;                // "Rank (id): name"
    std::string_view last_sanction;  // its type, when the user has had one
};

// ModeratorUserInfo (Arcturus's ModToolUserInfoComposer). Abusive calls, cautions and trade locks are counted nowhere (Arcturus
// never adds to its columns for them either); no e-mail address is kept.
class ModeratorUserInfoComposer : public Composer {
public:
    explicit ModeratorUserInfoComposer(ModeratedUser u) : Composer(packets::out::MODERATOR_USER_INFO), u_(std::move(u)) {}

protected:
    void body(Writer& w) const override {
        w.i32(u_.id).str(u_.username).str(u_.look).i32(u_.minutes_registered).i32(u_.minutes_since_login).boolean(u_.online);
        w.i32(u_.calls_for_help).i32(0).i32(0).i32(u_.bans).i32(0).str("").str("").i32(u_.id).i32(0).str("").str(u_.rank);
        if (!u_.last_sanction.empty()) w.str(u_.last_sanction).i32(31);
    }

private:
    ModeratedUser u_;
};

// ModeratorRoomInfo (Arcturus's ModToolRoomInfoComposer).
struct ModeratedRoom {
    int32_t id = 0, users = 0;
    bool owner_in_room = false;
    int32_t owner_id = 0;
    std::string_view owner_name, name, description;
    std::span<const std::string> tags;
};
class ModeratorRoomInfoComposer : public Composer {
public:
    explicit ModeratorRoomInfoComposer(ModeratedRoom r) : Composer(packets::out::MODERATOR_ROOM_INFO), r_(r) {}

protected:
    void body(Writer& w) const override {
        w.i32(r_.id).i32(r_.users).boolean(r_.owner_in_room).i32(r_.owner_id).str(r_.owner_name).boolean(true).str(r_.name);
        w.str(r_.description).i32(int32_t(r_.tags.size()));
        for (const std::string& t : r_.tags) w.str(t);
    }

private:
    ModeratedRoom r_;
};

// A line of a chat record as shown: when ("HH:mm"), who, what, and whether it is the one reported.
struct ShownLine {
    int64_t at_s = 0;
    int32_t user_id = 0;
    std::string_view username, message;
    bool highlighted = false;
};

// A chat record's context entry: a key, and an int (type 1) or a string (type 2).
struct ChatContext {
    std::string_view key;
    int32_t number = 0;
    std::string_view text;
    bool is_text = false;
};

// Nitro's ChatRecordData: [int8 record type][int16 n][key, type, value]...[int16 n][line]...
inline void write_chat_record(Writer& w, int8_t type, std::span<const ChatContext> context, std::span<const ShownLine> lines) {
    w.i8(type).i16(int16_t(context.size()));
    for (const ChatContext& c : context) {
        w.str(c.key).i8(c.is_text ? 2 : 1);
        if (c.is_text) w.str(c.text);
        else w.i32(c.number);
    }
    w.i16(int16_t(lines.size()));
    for (const ShownLine& l : lines) w.str(dates::hour_minute(l.at_s)).i32(l.user_id).str(l.username).str(l.message).boolean(l.highlighted);
}

// One room's chat, as the room chat log and a user's chat log show it.
struct ShownRoomChat {
    int32_t room_id = 0;
    std::string_view room_name;
    std::vector<ShownLine> lines;
};

inline void write_room_chat(Writer& w, const ShownRoomChat& c) {
    const ChatContext context[] = {{.key = "roomName", .text = c.room_name, .is_text = true}, {.key = "roomId", .number = c.room_id, .text = {}, .is_text = false}};
    write_chat_record(w, 1, context, c.lines);
}

// RoomChatlog (Arcturus's ModToolRoomChatlogComposer).
class RoomChatlogComposer : public Composer {
public:
    explicit RoomChatlogComposer(ShownRoomChat chat) : Composer(packets::out::ROOM_CHATLOG), chat_(std::move(chat)) {}

protected:
    void body(Writer& w) const override { write_room_chat(w, chat_); }

private:
    ShownRoomChat chat_;
};

// UserChatlog (Arcturus's ModToolUserChatlogComposer): what the user said, room by room.
class UserChatlogComposer : public Composer {
public:
    UserChatlogComposer(int32_t user_id, std::string_view username, std::vector<ShownRoomChat> visits)
        : Composer(packets::out::USER_CHATLOG), user_id_(user_id), username_(username), visits_(std::move(visits)) {}

protected:
    void body(Writer& w) const override {
        w.i32(user_id_).str(username_).i32(int32_t(visits_.size()));
        for (const ShownRoomChat& v : visits_) write_room_chat(w, v);
    }

private:
    int32_t user_id_;
    std::string_view username_;
    std::vector<ShownRoomChat> visits_;
};

// A room visit as RoomVisits shows it: when, as the hour (0 to 11, Calendar.HOUR's) and minute.
struct ShownVisit {
    int32_t room_id = 0;
    std::string_view room_name;
    int32_t hour = 0, minute = 0;
};

// RoomVisits (Arcturus's ModToolUserRoomVisitsComposer).
class RoomVisitsComposer : public Composer {
public:
    RoomVisitsComposer(int32_t user_id, std::string_view username, std::vector<ShownVisit> visits)
        : Composer(packets::out::ROOM_VISITS), user_id_(user_id), username_(username), visits_(std::move(visits)) {}

protected:
    void body(Writer& w) const override {
        w.i32(user_id_).str(username_).i32(int32_t(visits_.size()));
        for (const ShownVisit& v : visits_) w.i32(v.room_id).str(v.room_name).i32(v.hour).i32(v.minute);
    }

private:
    int32_t user_id_;
    std::string_view username_;
    std::vector<ShownVisit> visits_;
};

// CfhChatlog (Arcturus's ModToolIssueChatlogComposer): the chat a ticket is about. type: 1 room chat, 2 messenger.
class CfhChatlogComposer : public Composer {
public:
    CfhChatlogComposer(const Ticket& t, int8_t type, std::vector<ChatContext> context, std::vector<ShownLine> lines)
        : Composer(packets::out::CFH_CHATLOG), t_(t), type_(type), context_(std::move(context)), lines_(std::move(lines)) {}

protected:
    void body(Writer& w) const override {
        w.i32(t_.id).i32(t_.sender_id).i32(t_.reported_id).i32(t_.room_id);
        write_chat_record(w, type_, context_, lines_);
    }

private:
    const Ticket& t_;
    int8_t type_;
    std::vector<ChatContext> context_;
    std::vector<ShownLine> lines_;
};

// [int32 code][str message]: IssueCloseNotification (Arcturus's ModToolIssueHandledComposer), a moderator's message or what became
// of one's call for help; and CallForHelpResult (ModToolReportReceivedAlertComposer).
class CodeMessageComposer : public Composer {
public:
    // IssueCloseNotification's codes.
    static constexpr int32_t HANDLED = 0, USELESS = 1, ABUSIVE = 2;
    static constexpr int32_t REPORT_RECEIVED = 0;  // CallForHelpResult's
    CodeMessageComposer(uint16_t header, int32_t code, std::string message) : Composer(header), code_(code), message_(std::move(message)) {}

protected:
    void body(Writer& w) const override { w.i32(code_).str(message_); }

private:
    int32_t code_;
    std::string message_;
};

// CallForHelpPendingCalls (Arcturus's ReportRoomFormComposer): one's open calls, as strings: id, when (Unix seconds), message.
class PendingCallsComposer : public Composer {
public:
    explicit PendingCallsComposer(std::vector<const Ticket*> tickets) : Composer(packets::out::PENDING_CALLS_FOR_HELP), tickets_(std::move(tickets)) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(tickets_.size()));
        for (const Ticket* t : tickets_) w.str(std::to_string(t->id)).str(std::to_string(dates::unix_s(t->created_s))).str(t->message);
    }

private:
    std::vector<const Ticket*> tickets_;
};

// GuideReportingStatus (Arcturus's BullyReportRequestComposer) with nothing pending: a bully may be reported. Arcturus sends the
// code alone; Nitro reads a pending guide ticket after it, here all empty.
class GuideReportingStatusComposer : public Composer {
public:
    GuideReportingStatusComposer() : Composer(packets::out::GUIDE_REPORTING_STATUS) {}

protected:
    void body(Writer& w) const override { w.i32(0).i32(0).i32(0).boolean(false).str("").str("").str("").str(""); }
};

// SanctionStatus (Arcturus's ModToolSanctionInfoComposer): the user's last sanction and the next. With none: an alert, nothing on.
struct ShownSanction {
    bool had_one_before = false, on_probation = false;
    std::string_view type = "ALERT";
    int32_t hours = 0;
    std::string reason = "cfh.reason.EMPTY";
    std::string probation_start;  // Java's Date.toString
    std::string_view next_type = "ALERT";
    int32_t next_hours = 0;
    bool muted = false;
    std::string trade_locked_until;  // Java's Date.toString, or empty
};
class SanctionStatusComposer : public Composer {
public:
    explicit SanctionStatusComposer(ShownSanction s) : Composer(packets::out::SANCTION_STATUS), s_(std::move(s)) {}

protected:
    void body(Writer& w) const override {
        w.boolean(s_.had_one_before).boolean(s_.on_probation).str(s_.type).i32(s_.hours).i32(30).str(s_.reason).str(s_.probation_start);
        w.i32(0).str(s_.next_type).i32(s_.next_hours).i32(30).boolean(s_.muted).str(s_.trade_locked_until);
    }

private:
    ShownSanction s_;
};

// CallForHelpDisabled (Arcturus's HelperRequestDisabledComposer): a muted user may not call for help. No info link.
class CallForHelpDisabledComposer : public Composer {
public:
    CallForHelpDisabledComposer() : Composer(packets::out::CALL_FOR_HELP_DISABLED) {}

protected:
    void body(Writer& w) const override { w.str(""); }
};

}  // namespace hotel
