#include "commands.hpp"

#include <cctype>
#include <charconv>

namespace commands {

namespace {
char lower(char c) { return char(std::tolower(static_cast<unsigned char>(c))); }
}  // namespace

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}

std::string replace(std::string text, std::string_view what, std::string_view with) {
    if (what.empty()) return text;
    for (size_t at = 0; (at = text.find(what, at)) != std::string::npos; at += with.size()) text.replace(at, what.size(), with);
    return text;
}

Commands::Commands(hotel::api::Api& api, hotel::api::Local::Options options) : client_(api, std::move(options)) {
    client_.commands.on_invoked([this](const api::commands::Invoked& invoked) { on_invoked(invoked); });
}

void Commands::add(const Command& command) {
    table_.push_back(&command);
    client_.commands.register_command({.keys = std::vector<std::string>(command.keys.begin(), command.keys.end()),
                                       .permission = std::string(command.permission),
                                       .default_ranks = std::string(command.ranks)});
}

const Command* Commands::find(std::string_view key) const {
    for (const Command* c : table_)
        for (std::string_view k : c->keys)
            if (iequals(k, key)) return c;
    return nullptr;
}

// The hotel has checked the user may use the command (Arcturus's handleCommand), and told the room they stopped typing: it runs.
void Commands::on_invoked(const api::commands::Invoked& invoked) {
    const Command* command = invoked.words.empty() ? nullptr : find(invoked.words[0]);
    if (!command) {
        client_.commands.outcome({.line_id = invoked.line_id, .kind = api::commands::Outcome::Kind::SAID});
        return;
    }
    command->handle(std::make_shared<Call>(client_, invoked.line_id, invoked.user_id, invoked.room_id, invoked.rank, invoked.words));
}

std::optional<int32_t> java_int(std::string_view s) {
    if (!s.empty() && s[0] == '+') s.remove_prefix(1);
    int32_t n = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (s.empty() || ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
    return n;
}

hotel::api::Grants member_grants() {
    return hotel::api::Grants()
        .allow<rooms::GetRoom, rooms::SetRoom, rooms::GetRights, rooms::GetUnit, rooms::GetTile, rooms::GetItems, rooms::CountActive,
               rooms::Whisper, rooms::Typing, rooms::RefreshStatus, rooms::Sit, rooms::Stand, rooms::Lie, rooms::SetBodyRotation,
               rooms::GiveEffect, rooms::GiveHandItem, rooms::PickUp, rooms::Reload>()
        .allow<users::GetUser, users::HasPermission, users::SetUser, users::CountOnline, users::Alert, users::ShowMessages,
               users::SendPerks>()
        .allow<inventory::EmptyItems, inventory::ShowItems, inventory::Refresh, inventory::NotifyNew>()
        .module<bots::Api>()
        .module<pets::Api>()
        .module<settings::Api>()
        .module<api::commands::Api>();
}

std::unique_ptr<Commands> start(hotel::api::Api& api, hotel::api::Local::Runs runs) {
    auto commands = std::make_unique<Commands>(
        api, hotel::api::Local::Options{.runs = runs, .name = "chat commands", .stack_bytes = 12 * 1024, .grants = member_grants()});
    add_arcturus_commands(*commands);
    return commands;
}

}  // namespace commands
