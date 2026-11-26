// Call-for-help (report) categories and topics, sent to the client at login (CfhTopicsMessage). A compiled-in copy of the
// support_cfh_categories and support_cfh_topics tables in clusterfuck's default-database/base_database.sql, by id. Names are the
// internal ones, which the client looks up in its texts. The source data spells topic 24 "accunt.payment"; it is corrected here.
// A topic's reply (auto_reply) is what the reporter is told: when the report is received, and again when a topic not for the
// moderators handles it by itself (hotel/moderation/reports.cpp).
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
    std::string_view reply = {};  // empty for none (NULL in the table)
};

struct Category {
    int32_t id;
    std::string_view name;
    std::span<const Topic> topics;
};

// The replies, each once.
inline constexpr std::string_view REPLY_CYBER =
    "Thank you for reporting someone for sexual talk. We have put this user on ignore for you. This means that you can no longer see what they are saying. To turn ignore off for this person you need to click on them and press 'Listen'. We will take a look at this.";
inline constexpr std::string_view REPLY_CASINO =
    "Habbo does not get involved with the casino community due to cases being complex and hard to track. Players gamble at their own risk. When the fun stops, stop.";
inline constexpr std::string_view REPLY_TROLLING =
    "Thanks for your report. Please call a moderator to the room by following these steps.\r\n1. Under the Help window click on 'Get immediate help'.\r\n2. Then click on 'Chat to a Moderator'.\r\n3. Let them know that somebody is trolling in the room.\r\n4. A moderator will open a chat session with you to resolve the problem.";
inline constexpr std::string_view REPLY_BLOCKING =
    "Thanks for your report. Please call a moderator to the room by following these steps.\r\n1. Under the Help window click on 'Get immediate help'.\r\n2. Then click on 'Chat to a Moderator'.\r\n3. Let them know that somebody is blocking in the room.\r\n4. A moderator will open a chat session with you to resolve the problem.";
inline constexpr std::string_view REPLY_FLOODING =
    "Thanks for your report. Please call a moderator to the room by following these steps.\r\n1. Under the Help window click on 'Get immediate help'.\r\n2. Then click on 'Chat to a Moderator'.\r\n3. Let them know that somebody is flooding the room.\r\n4. A moderator will open a chat session with you to resolve the problem.";
inline constexpr std::string_view REPLY_IGNORED =
    "We have put this user on ignore for you. This means that you can no longer see what they are saying. To turn ignore off for this person you need to click on them and press 'Listen'";
inline constexpr std::string_view REPLY_USERNAME =
    "It is currently not possible to change your username in Habbo. When that feature becomes available you'll be sure to know! :)";
inline constexpr std::string_view REPLY_PAYMENT =
    "Thanks for your report. Unfortunately Game Moderators cannot help with payment issues. Please report your payment issue to us at the help desk on the website where our team of specialists will get back to you.";
inline constexpr std::string_view REPLY_HELPDESK =
    "Please use the helpdesk on the website for help with this matter.";
inline constexpr std::string_view REPLY_SAFETY =
    "We work very hard to ensure that Habbo is safe for all that play. This involves using only the best security technology. We would like to thank you for reporting this to us, but we don't think this person is capable of hacking Habbo :)";
inline constexpr std::string_view REPLY_HACKED =
    "There is no way that another Habbo can hack you without knowing your Habbo password or Habbo email address. Please make sure that you are using a secure password which is not easy to remember. We recommend passwords which include letters and numbers such as fl0w3rs. If you wanted to be even more secure you could include a special letter, such as fl0w3r$.\r\n\r\nTo change your Habbo password go to your profile on the website.";

inline constexpr Topic TOPICS_CYBER[] = {
    {1, "cyber.sextalk", Action::AutoIgnore, REPLY_CYBER},
    {2, "cyber.asking", Action::AutoIgnore, REPLY_CYBER},
    {3, "cyber.offering", Action::AutoIgnore, REPLY_CYBER},
    {4, "cyber.porn", Action::Mods},
};
inline constexpr Topic TOPICS_SCAMMING[] = {
    {5, "scamming.scamsite", Action::Mods},
    {6, "scamming.sellingirl", Action::Mods},
    {7, "scamming.stealingfurni", Action::Mods},
    {8, "scamming.account", Action::Mods},
    {9, "scamming.casino", Action::AutoReply, REPLY_CASINO},
};
inline constexpr Topic TOPICS_BADWORDS[] = {
    {10, "badwords.roomname", Action::Mods},
    {11, "badwords.roomdesc", Action::Mods},
    {12, "badwords.username", Action::Mods},
    {13, "badwords.motto", Action::Mods},
    {14, "badwords.grouporevent", Action::Mods},
};
inline constexpr Topic TOPICS_BADBEHAVIOR[] = {
    {15, "badbehavior.trolling", Action::AutoReply, REPLY_TROLLING},
    {16, "badbehavior.blocking", Action::AutoReply, REPLY_BLOCKING},
    {17, "badbehavior.flooding", Action::AutoReply, REPLY_FLOODING},
    {18, "badbehavior.young", Action::Mods},
    {19, "badbehavior.staffimpersonation", Action::Mods},
    {20, "badbehavior.offensive", Action::AutoIgnore, REPLY_IGNORED},
    {21, "badbehavior.hate", Action::AutoIgnore, REPLY_IGNORED},
    {22, "badbehavior.violence", Action::AutoIgnore, REPLY_IGNORED},
};
inline constexpr Topic TOPICS_ACCOUNT[] = {
    {23, "account.username", Action::AutoReply, REPLY_USERNAME},
    {24, "account.payment", Action::AutoReply, REPLY_PAYMENT},
    {25, "account.earn", Action::AutoReply, REPLY_PAYMENT},
    {26, "account.other", Action::AutoReply, REPLY_HELPDESK},
};
inline constexpr Topic TOPICS_HACKING[] = {
    {27, "hacking.game", Action::AutoReply, REPLY_SAFETY},
    {28, "hacking.player", Action::AutoReply, REPLY_HACKED},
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

// The topic with this id, or nullptr (Arcturus's getCfhTopic).
constexpr const Topic* find_topic(int32_t id) {
    for (const Category& c : CATEGORIES)
        for (const Topic& t : c.topics)
            if (t.id == id) return &t;
    return nullptr;
}

}  // namespace hotel::cfh
