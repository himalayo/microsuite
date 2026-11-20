// Call-for-help (report) categories and topics, sent to the client at login (CfhTopicsMessage). A compiled-in copy of the
// support_cfh_categories and support_cfh_topics tables in clusterfuck's default-database/base_database.sql, by id. Names are the
// internal ones, which the client looks up in its texts. The source data spells topic 24 "accunt.payment"; it is corrected here.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace hotel::cfh {

// What happens to a report on the topic. The client gets the lower-case name.
enum class Action : uint8_t { Mods, AutoReply, AutoIgnore };

constexpr std::string_view action_name(Action a) {
    switch (a) {
        case Action::AutoReply: return "auto_reply";
        case Action::AutoIgnore: return "auto_ignore";
        default: return "mods";
    }
}

struct Topic {
    int32_t id;
    std::string_view name;
    Action action;
};

struct Category {
    int32_t id;
    std::string_view name;
    std::span<const Topic> topics;
};

inline constexpr Topic TOPICS_CYBER[] = {
    {1, "cyber.sextalk", Action::AutoIgnore},
    {2, "cyber.asking", Action::AutoIgnore},
    {3, "cyber.offering", Action::AutoIgnore},
    {4, "cyber.porn", Action::Mods},
};
inline constexpr Topic TOPICS_SCAMMING[] = {
    {5, "scamming.scamsite", Action::Mods},
    {6, "scamming.sellingirl", Action::Mods},
    {7, "scamming.stealingfurni", Action::Mods},
    {8, "scamming.account", Action::Mods},
    {9, "scamming.casino", Action::AutoReply},
};
inline constexpr Topic TOPICS_BADWORDS[] = {
    {10, "badwords.roomname", Action::Mods},
    {11, "badwords.roomdesc", Action::Mods},
    {12, "badwords.username", Action::Mods},
    {13, "badwords.motto", Action::Mods},
    {14, "badwords.grouporevent", Action::Mods},
};
inline constexpr Topic TOPICS_BADBEHAVIOR[] = {
    {15, "badbehavior.trolling", Action::AutoReply},
    {16, "badbehavior.blocking", Action::AutoReply},
    {17, "badbehavior.flooding", Action::AutoReply},
    {18, "badbehavior.young", Action::Mods},
    {19, "badbehavior.staffimpersonation", Action::Mods},
    {20, "badbehavior.offensive", Action::AutoIgnore},
    {21, "badbehavior.hate", Action::AutoIgnore},
    {22, "badbehavior.violence", Action::AutoIgnore},
};
inline constexpr Topic TOPICS_ACCOUNT[] = {
    {23, "account.username", Action::AutoReply},
    {24, "account.payment", Action::AutoReply},
    {25, "account.earn", Action::AutoReply},
    {26, "account.other", Action::AutoReply},
};
inline constexpr Topic TOPICS_HACKING[] = {
    {27, "hacking.game", Action::AutoReply},
    {28, "hacking.player", Action::AutoReply},
    {29, "hacking.furni", Action::Mods},
    {30, "hacking.room", Action::Mods},
    {31, "hacking.character", Action::Mods},
    {32, "hacking.other", Action::Mods},
};

inline constexpr Category CATEGORIES[] = {
    {1, "cyber", TOPICS_CYBER},
    {2, "scamming", TOPICS_SCAMMING},
    {3, "badwords", TOPICS_BADWORDS},
    {4, "badbehavior", TOPICS_BADBEHAVIOR},
    {5, "account", TOPICS_ACCOUNT},
    {6, "hacking", TOPICS_HACKING},
};

}  // namespace hotel::cfh
