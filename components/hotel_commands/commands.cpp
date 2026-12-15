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
    client_.api().on_event([this](const hotel_api_Event& e) {
        if (e.which_module == hotel_api_Event_commands_tag && e.module.commands.which_event == hotel_commands_Event_invoked_tag)
            on_invoked(e.module.commands.event.invoked);
    });
}

void Commands::add(const Command& command) {
    table_.push_back(&command);
    client_.register_command(command.keys, command.permission, command.ranks);
}

const Command* Commands::find(std::string_view key) const {
    for (const Command* c : table_)
        for (std::string_view k : c->keys)
            if (iequals(k, key)) return c;
    return nullptr;
}

// The hotel has checked the user may use the command (Arcturus's handleCommand), and told the room they stopped typing: it runs.
void Commands::on_invoked(const hotel_commands_Invoked& invoked) {
    std::vector<std::string> words;
    for (pb_size_t i = 0; i < invoked.words_count; i++) words.emplace_back(invoked.words[i] ? invoked.words[i] : "");
    const Command* command = words.empty() ? nullptr : find(words[0]);
    if (!command) return client_.outcome(invoked.line_id, Outcome::Said);
    command->handle(std::make_shared<Call>(client_, invoked.line_id, invoked.user_id, invoked.room_id, invoked.rank, std::move(words)));
}

std::optional<int32_t> java_int(std::string_view s) {
    if (!s.empty() && s[0] == '+') s.remove_prefix(1);
    int32_t n = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (s.empty() || ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
    return n;
}

hotel::api::Grants member_grants() {
    hotel::api::Grants g;
    g.calls(hotel_api_Request_rooms_tag,
            {hotel_rooms_Request_get_room_tag, hotel_rooms_Request_set_room_tag, hotel_rooms_Request_get_rights_tag,
             hotel_rooms_Request_get_unit_tag, hotel_rooms_Request_get_tile_tag, hotel_rooms_Request_get_items_tag,
             hotel_rooms_Request_count_active_tag, hotel_rooms_Request_whisper_tag, hotel_rooms_Request_typing_tag,
             hotel_rooms_Request_refresh_status_tag, hotel_rooms_Request_sit_tag, hotel_rooms_Request_stand_tag, hotel_rooms_Request_lie_tag,
             hotel_rooms_Request_set_body_rotation_tag, hotel_rooms_Request_give_effect_tag, hotel_rooms_Request_give_hand_item_tag,
             hotel_rooms_Request_pick_up_tag, hotel_rooms_Request_reload_tag});
    g.calls(hotel_api_Request_users_tag,
            {hotel_users_Request_get_user_tag, hotel_users_Request_has_permission_tag, hotel_users_Request_set_user_tag,
             hotel_users_Request_count_online_tag, hotel_users_Request_alert_tag, hotel_users_Request_show_messages_tag,
             hotel_users_Request_send_perks_tag});
    g.calls(hotel_api_Request_inventory_tag, {hotel_inventory_Request_empty_items_tag, hotel_inventory_Request_show_items_tag,
                                              hotel_inventory_Request_refresh_tag, hotel_inventory_Request_notify_new_tag});
    g.module(hotel_api_Request_bots_tag).module(hotel_api_Request_pets_tag).module(hotel_api_Request_settings_tag);
    g.module(hotel_api_Request_commands_tag);
    return g;
}

std::unique_ptr<Commands> start(hotel::api::Api& api, hotel::api::Local::Runs runs) {
    auto commands = std::make_unique<Commands>(
        api, hotel::api::Local::Options{.runs = runs, .name = "chat commands", .stack_bytes = 12 * 1024, .grants = member_grants()});
    add_arcturus_commands(*commands);
    return commands;
}

}  // namespace commands
