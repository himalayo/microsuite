// Calls for help (tickets, Arcturus's ModToolIssue): what users report, for the moderators to pick up, work on and close. Open and
// picked ones are kept in RAM and saved (hotel/persist); a closed one is gone, as Arcturus forgets it (its database keeps it).
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace hotel {

enum class TicketState : int32_t { Closed = 0, Open = 1, Picked = 2 };

// Arcturus's ModToolTicketType: what was reported. Only these are made here.
enum class TicketType : int32_t { Normal = 1, Automatic = 3, GuideSystem = 5, Im = 6, Room = 7, Guardian = 9, Discussion = 11, Photo = 14 };

// A line of chat a report carried: from the messenger, as the reporter's client quoted it.
struct TicketLine {
    int32_t user_id = 0;
    std::string username;
    std::string message;
};

struct Ticket {
    int32_t id = 0;
    TicketState state = TicketState::Open;
    TicketType type = TicketType::Normal;
    int32_t category = 1;  // the call-for-help topic (hotel/users/cfh.hpp), as Arcturus keeps it
    int64_t created_s = 0;
    int32_t sender_id = 0;
    std::string sender_name;
    int32_t reported_id = 0;
    std::string reported_name;
    int32_t room_id = 0;
    // A forum report's (Discussion): the group, the thread and the post, -1 for none (a thread reported whole).
    int32_t group_id = -1, thread_id = -1, post_id = -1;
    // The moderator who picked it: -1 until someone has, 0 once released (as Arcturus's modId), with their name.
    int32_t mod_id = -1;
    std::string mod_name;
    std::string message;
    std::vector<TicketLine> chat;
    // A report on a topic not for the moderators handles itself then, if still open (hotel/moderation/reports.cpp); 0 for none.
    // Not saved: after a restart the moderators have it.
    int64_t self_handled_at_s = 0;
};

class TicketStore {
public:
    // on_change(id) is called after a ticket is made or closed, and whenever changed(ticket) is: hotel/persist saves it from it.
    explicit TicketStore(std::function<void(int32_t)> on_change = {}) : on_change_(std::move(on_change)) {}
    TicketStore(const TicketStore&) = delete;
    TicketStore& operator=(const TicketStore&) = delete;

    // A new open ticket with the next id (never reused), or nullptr when core::MAX_TICKETS are open.
    Ticket* create(int64_t now_s);
    Ticket* find(int32_t id);
    // The ticket closed: told to on_change, then gone.
    void close(int32_t id);
    void changed(const Ticket& t) {
        if (on_change_) on_change_(t.id);
    }

    // ---- for hotel/persist ----
    // A saved ticket with its saved id, to fill in; nullptr when the id is taken or not positive. Later ids come after it.
    Ticket* restore(int32_t id);
    int32_t next_id() const { return next_id_; }
    void reserve_ids(int32_t next) { next_id_ = std::max(next_id_, next); }

    // Every ticket, by id.
    auto all() const { return tickets_ | std::views::values; }
    auto all() { return tickets_ | std::views::values; }
    size_t size() const { return tickets_.size(); }

private:
    std::function<void(int32_t)> on_change_;
    std::map<int32_t, Ticket> tickets_;
    int32_t next_id_ = 1;
};

}  // namespace hotel
