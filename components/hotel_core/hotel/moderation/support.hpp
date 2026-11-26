// The mod tool's fixed data: a compiled-in copy of support_presets, support_issue_categories and sanction_levels in clusterfuck's
// default-database/base_database.sql, and the emulator_texts its answers use. The call-for-help topics, which users see too, are
// hotel/users/cfh.hpp's. Changing any of it means rebuilding, as with the ranks (hotel/common/permissions.hpp).
//
// Arcturus reads these with hotel.sanctions.enabled, which the data turns on: every sanction goes up one level of
// SANCTION_LEVELS, whatever the moderator chose, and that level's type is what happens.
#pragma once

#include <cstdint>
#include <string_view>

namespace hotel::moderation {

// The mod tool's message templates (support_presets): for users, and for rooms.
inline constexpr std::string_view USER_PRESETS[] = {"You're banned.", "Other message."};
inline constexpr std::string_view ROOM_PRESETS[] = {"Some message", "Configurable in support_presets table."};

// The issue categories' names (support_issue_categories), by id from 1. (Their presets, support_issue_presets, are only a
// topic's default sanction, which no topic of the data has.)
inline constexpr std::string_view ISSUE_CATEGORIES[] = {"PII", "Whatever"};

enum class SanctionType : uint8_t { Alert, Mute, Ban };

constexpr std::string_view sanction_name(SanctionType t) {
    switch (t) {
        case SanctionType::Mute: return "MUTE";
        case SanctionType::Ban: return "BAN";
        default: return "ALERT";
    }
}

// One step of the sanctions ladder: what it does, for how many hours (a mute's or a ban's), and how long the user is on probation
// after it.
struct SanctionLevel {
    int32_t level;
    SanctionType type;
    int32_t hours;
    int32_t probation_days;
};

inline constexpr SanctionLevel SANCTION_LEVELS[] = {
    {1, SanctionType::Alert, 0, 30},   {2, SanctionType::Mute, 1, 30},   {3, SanctionType::Ban, 18, 30},
    {4, SanctionType::Ban, 168, 30},   {5, SanctionType::Ban, 720, 60},  {6, SanctionType::Ban, 720, 60},
    {7, SanctionType::Ban, 876581, 876581},
};
constexpr int32_t TOP_SANCTION_LEVEL = 7;

// The level, or nullptr past the last (Arcturus has none either, and fails there: the top level is kept instead).
constexpr const SanctionLevel* find_sanction_level(int32_t level) {
    for (const SanctionLevel& l : SANCTION_LEVELS)
        if (l.level == level) return &l;
    return nullptr;
}

// emulator_texts and settings the answers use.
inline constexpr std::string_view INAPPROPRIATE_ROOM_NAME = "Inappropriate to hotel management.";  // hotel.room.inappropriate.title
inline constexpr std::string_view USER_NOT_FOUND = "Habbo not found.";  // generic.user.not_found, %user% the hotel's player name
inline constexpr std::string_view PICK_FAILED = "Picking issue failedd: <br>Ticket already picked or does not exist!";
inline constexpr std::string_view NOT_TICKET_OWNER = "You are not the moderator currently handling the ticket.";

// The most open tickets ModeratorInit lists (Arcturus's).
constexpr size_t INIT_TICKETS = 100;
// How long after a report on a topic not for the moderators it handles itself (Arcturus's 30 seconds).
constexpr int64_t SELF_HANDLED_AFTER_S = 30;

}  // namespace hotel::moderation
