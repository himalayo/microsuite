#include "commands.hpp"

#include <cctype>

namespace commands {

namespace {

constexpr size_t MAX_WORDS = 32;  // words past these are not looked at; no command takes as many

// Java's String.split(" "): at each space, trailing empty parts dropped; an empty string is one empty part.
std::vector<std::string> split(std::string_view line) {
    std::vector<std::string> out;
    for (size_t at = 0; out.size() < MAX_WORDS;) {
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

Commands::Commands(hotel::api::Api& api, hotel::api::Local::Runs runs)
    : client_(api, {.runs = runs, .name = "chat commands", .stack_bytes = 12 * 1024}) {
    client_.api().on_event([this](const hotel_api_Event& e) {
        if (e.which_module != hotel_api_Event_rooms_tag || e.module.rooms.which_event != hotel_rooms_Event_intercepted_tag) return;
        const hotel_rooms_Intercepted& line = e.module.rooms.event.intercepted;
        on_line(line.line_id, line.user_id, line.room_id, line.text ? line.text : "");
    });
    const std::string prefix = ":";
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_intercept_tag;
    r.module.rooms.call.intercept.prefix = const_cast<char*>(prefix.c_str());
    client_.api().call(r);
}

const Command* Commands::find(std::string_view key) const {
    for (const Command* c : table_)
        for (std::string_view k : c->keys)
            if (iequals(k, key)) return c;
    return nullptr;
}

// Arcturus's handleCommand: the command, if the user's rank may use it (hasPermission(permission, the room's rights ||
// acc_placefurni || the room's group's rights) for a '2'); then the room sees the user stop typing, and the command runs.
void Commands::on_line(uint32_t line_id, int32_t user_id, int32_t room_id, std::string text) {
    Client& hotel = client_;
    std::vector<std::string> words = text.starts_with(':') ? split(std::string_view(text).substr(1)) : std::vector<std::string>{};
    const Command* command = words.empty() ? nullptr : find(words[0]);
    if (!command) return hotel.verdict(line_id, false);
    hotel.user(user_id, [&hotel, command, line_id, user_id, room_id, words = std::move(words)](const std::optional<User>& user) mutable {
        const size_t rank = user ? size_t(user->rank) - 1 : command->ranks.size();
        const char access = rank < command->ranks.size() ? command->ranks[rank] : '0';
        auto run = [&hotel, command, line_id, user_id, room_id, rank, words = std::move(words)]() mutable {
            hotel.typing(user_id, false);
            command->handle(std::make_shared<Call>(hotel, line_id, user_id, room_id, int32_t(rank) + 1, std::move(words)));
        };
        if (access == '1') return run();
        if (access != '2') return hotel.verdict(line_id, false);
        hotel.rights(room_id, user_id, [&hotel, line_id, user_id, run = std::move(run)](const std::optional<Rights>& rights) mutable {
            if (rights && (rights->rights || rights->group_rights >= 2)) return run();
            hotel.has_permission(user_id, "acc_placefurni", [&hotel, line_id, run = std::move(run)](bool allowed) mutable {
                if (allowed) return run();
                hotel.verdict(line_id, false);
            });
        });
    });
}

std::unique_ptr<Commands> start(hotel::api::Api& api, hotel::api::Local::Runs runs) {
    auto commands = std::make_unique<Commands>(api, runs);
    add_arcturus_commands(*commands);
    return commands;
}

}  // namespace commands
