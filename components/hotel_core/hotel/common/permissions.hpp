// Ranks and their permissions: a fixed table compiled in, instead of Arcturus's permissions table in MySQL. Changing a rank
// means rebuilding. In exchange, checks are a field read, a misspelled permission is a compile error rather than a silent "no", and
// the table lives in flash, not RAM.
//
// The rows are the 7 ranks of the permissions table in clusterfuck's default-database/base_database.sql. Arcturus has about 190
// permission columns. A permission is added here, as an Access field, only once a feature checks it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>

namespace hotel {

// A permission's value: Arcturus's '0', '1' and '2'.
enum class Access : uint8_t {
    No,
    Yes,
    OwnRoom,  // only in rooms the user owns
};

constexpr bool allowed(Access a, bool in_own_room) { return a == Access::Yes || (a == Access::OwnRoom && in_own_room); }

struct Rank {
    int32_t id = 0;
    int32_t level = 1;  // sent to the client as its security level (UserPermissions)
    // string_view, not std::string, so the table below can be constexpr: it points at the literals in flash instead of copying them
    // to the heap at startup.
    std::string_view name = "user";
    std::string_view badge = "";
    int32_t room_effect = 0;  // the effect the rank's users wear on entering a room
    std::string_view prefix = "";
    std::string_view prefix_color = "";
    // Arcturus's auto_*_amount columns: what its schedulers hand out every interval. Kept for the data; nothing pays them out here.
    int32_t diamonds_timer_amount = 0;  // auto_points_amount
    int32_t credits_timer_amount = 0;
    int32_t pixels_timer_amount = 0;
    int32_t gotw_timer_amount = 0;

    // ---- permissions ----
    Access ambassador = Access::No;        // acc_ambassador
    Access infinite_friends = Access::No;  // acc_infinite_friends
    Access any_room_owner = Access::No;    // acc_anyroomowner: owner of every room
    Access enter_any_room = Access::No;    // acc_enteranyroom: past locks and passwords
    Access full_rooms = Access::No;        // acc_fullrooms: into full rooms
    Access chat_no_flood = Access::No;     // acc_chat_no_flood: never flood muted
    Access chat_no_limit = Access::No;     // acc_chat_no_limit: talk heard across the whole room
    Access chat_no_filter = Access::No;    // acc_chat_no_filter: chat is not run through a room's word filter
    Access no_mute = Access::No;           // acc_nomute
    Access see_whispers = Access::No;      // acc_see_whispers: others' whispers, as "To name: ..."
    Access catalog_ids = Access::No;       // acc_catalog_ids: the catalog's page ids after their captions
    Access infinite_credits = Access::No;  // acc_infinite_credits: buys without paying credits
    Access infinite_points = Access::No;   // acc_infinite_points: buys without paying activity points
    // Only told to the client, in its perks (UserPerks): nothing here checks them yet.
    Access helper_use_guide_tool = Access::No;      // acc_helper_use_guide_tool
    Access helper_give_guide_tours = Access::No;    // acc_helper_give_guide_tours
    Access helper_judge_chat_reviews = Access::No;  // acc_helper_judge_chat_reviews
    Access floorplan_editor = Access::No;           // acc_floorplan_editor
    Access camera = Access::No;                     // acc_camera
    Access unkickable = Access::No;                 // acc_unkickable: never kicked, banned or muted out of a room
    Access mute_anyone = Access::No;                // cmd_mute: mutes in any room, as if with rights there
    Access move_rotate = Access::No;                // acc_moverotate: moves and turns furniture in any room
    Access place_furni = Access::No;                // acc_placefurni: moves wall furniture in any room
    Access enable_others = Access::No;              // acc_enable_others: :enable gives others in the room an effect
    Access empty_others = Access::No;               // acc_empty_others: :empty and the like empty another user's inventory
    Access unlimited_pets = Access::No;             // acc_unlimited_pets: past the limits of pets in a room and an inventory
    Access unlimited_bots = Access::No;             // acc_unlimited_bots: and of bots
    Access trade_anywhere = Access::No;             // acc_trade_anywhere: trades in rooms that do not allow it
    Access ads_background = Access::No;             // acc_ads_background: sets an ad background's image
    Access any_chat_color = Access::No;             // acc_anychatcolor: chooses the staff chat bubbles too
    Access guild_admin = Access::No;                // acc_guild_admin: runs any group as its owner
    Access staff_pick = Access::No;                 // acc_staff_pick: picks rooms for the navigator's Staff Picks
    // The mod tool (hotel/moderation): using it at all, and what its parts show (ModeratorInit's flags).
    Access support_tool = Access::No;     // acc_supporttool: the mod tool, its lookups, sanctions and tickets
    Access modtool_ticket_q = Access::No;  // acc_modtool_ticket_q: the open tickets in ModeratorInit
    Access modtool_user_logs = Access::No;  // acc_modtool_user_logs
    Access modtool_user_alert = Access::No;  // acc_modtool_user_alert
    Access modtool_user_kick = Access::No;   // acc_modtool_user_kick
    Access modtool_user_ban = Access::No;    // acc_modtool_user_ban
    Access modtool_room_info = Access::No;   // acc_modtool_room_info
    Access modtool_room_logs = Access::No;   // acc_modtool_room_logs

    // Worked out from prefix, as Arcturus does, so the two can never disagree.
    constexpr bool has_prefix() const { return !prefix.empty(); }
};

// The whole mod tool, as ranks 3, 4, 5 and 7 have it.
#define MOD_TOOL                                                                                                                   \
    .support_tool = Access::Yes, .modtool_ticket_q = Access::Yes, .modtool_user_logs = Access::Yes,                                \
    .modtool_user_alert = Access::Yes, .modtool_user_kick = Access::Yes, .modtool_user_ban = Access::Yes,                          \
    .modtool_room_info = Access::Yes, .modtool_room_logs = Access::Yes

// Ordered by id, starting at 1.
inline constexpr Rank RANKS[] = {
    {.id = 1, .level = 1, .name = "Member"},
    // The data gives VIP the mod tool, with none of its parts; and Super Mod none of it.
    {.id = 2, .level = 2, .name = "VIP", .support_tool = Access::Yes},
    {.id = 3, .level = 3, .name = "X", MOD_TOOL},
    {.id = 4, .level = 4, .name = "Support", MOD_TOOL},
    {.id = 5, .level = 5, .name = "Moderator", MOD_TOOL},
    {.id = 6, .level = 6, .name = "Super Mod"},
    {.id = 7, .level = 7, .name = "Administrator", .badge = "ADM", .prefix = "ADM", .prefix_color = "#A1A1A1", .ambassador = Access::Yes,
     .infinite_friends = Access::Yes, .any_room_owner = Access::Yes, .enter_any_room = Access::Yes, .full_rooms = Access::Yes,
     .chat_no_flood = Access::Yes, .chat_no_limit = Access::Yes, .chat_no_filter = Access::Yes, .no_mute = Access::Yes, .see_whispers = Access::Yes,
     .catalog_ids = Access::Yes, .infinite_credits = Access::Yes, .infinite_points = Access::Yes, .helper_use_guide_tool = Access::Yes,
     .helper_give_guide_tours = Access::Yes, .helper_judge_chat_reviews = Access::Yes, .floorplan_editor = Access::Yes,
     .camera = Access::Yes, .unkickable = Access::Yes, .mute_anyone = Access::Yes,
     .move_rotate = Access::Yes, .place_furni = Access::Yes, .enable_others = Access::Yes,
     .empty_others = Access::Yes, .unlimited_pets = Access::Yes, .unlimited_bots = Access::Yes, .trade_anywhere = Access::Yes, .ads_background = Access::Yes, .any_chat_color = Access::Yes,
     .guild_admin = Access::Yes, .staff_pick = Access::Yes, MOD_TOOL},
};
#undef MOD_TOOL

// Effects only some ranks may put on by command (Arcturus's special_enables: effect id, the lowest rank).
inline constexpr std::pair<int32_t, int32_t> SPECIAL_ENABLES[] = {{102, 5}, {178, 5}, {136, 5}};

// Arcturus's isEffectBlocked: the effect needs a higher rank than this.
constexpr bool effect_blocked(int32_t effect, int32_t rank) {
    for (const auto& [id, min_rank] : SPECIAL_ENABLES)
        if (id == effect) return min_rank > rank;
    return false;
}

inline constexpr const Rank& DEFAULT_RANK = RANKS[0];  // what a new user gets

// The rank with this id, or nullptr.
constexpr const Rank* find_rank(int32_t id) {
    for (const Rank& r : RANKS)
        if (r.id == id) return &r;
    return nullptr;
}

// Who may use each chat command, by its permission (the permissions table's cmd_* columns), for the commands the hotel's API serves
// (hotel/commands/api.hpp): one character per rank, from rank 1, as the column has them: '0' no, '1' yes, '2' only where the user
// has rights in the room. A rank past the end may not. A permission not here is had by no one, unless the client that registered
// the command said who has it, as a plugin declares its own.
struct CommandAccess {
    std::string_view permission;
    std::string_view ranks;
};
inline constexpr CommandAccess COMMAND_ACCESS[] = {
    // members'
    {"cmd_allow_trading", "1111111"}, {"cmd_bots", "1111111"}, {"cmd_commands", "1111111"}, {"cmd_coords", "1000001"},
    {"cmd_diagonal", "1111111"}, {"cmd_ejectall", "1111111"}, {"cmd_empty", "1111111"}, {"cmd_empty_bots", "1111111"},
    {"cmd_empty_pets", "1111111"}, {"cmd_enable", "1111111"}, {"cmd_freeze_bots", "0111111"}, {"cmd_hand_item", "0111111"},
    {"cmd_hidewired", "2222221"}, {"cmd_pickall", "1111111"}, {"cmd_reload_room", "2222221"}, {"cmd_setspeed", "1111111"},
    // staff's
    {"cmd_alert", "0000001"}, {"cmd_badge", "0000001"}, {"cmd_credits", "0000001"}, {"cmd_danceall", "0000001"},
    {"cmd_disconnect", "0000001"}, {"cmd_duckets", "0000001"}, {"cmd_faceless", "0000001"}, {"cmd_fastwalk", "0000001"},
    {"cmd_freeze", "0000001"}, {"cmd_ha", "0000001"}, {"cmd_invisible", "0000001"}, {"cmd_kickall", "0000001"},
    {"cmd_mimic", "0000001"}, {"cmd_moonwalk", "0000001"}, {"cmd_mute", "0000001"}, {"cmd_points", "0000001"},
    {"cmd_pull", "0000001"}, {"cmd_push", "0000001"}, {"cmd_roomalert", "0000001"}, {"cmd_roomeffect", "0000001"},
    {"cmd_roommute", "0000001"}, {"cmd_say", "0000001"}, {"cmd_setmax", "0000001"}, {"cmd_staffonline", "0000001"},
    {"cmd_summon", "0000001"}, {"cmd_teleport", "0000001"}, {"cmd_transform", "0000001"}, {"cmd_unmute", "0000001"},
    {"cmd_userinfo", "0000001"},
};

// The command permission's row, or nullptr for one the hotel does not have.
constexpr const CommandAccess* find_command_access(std::string_view permission) {
    for (const CommandAccess& a : COMMAND_ACCESS)
        if (a.permission == permission) return &a;
    return nullptr;
}

static_assert(
    [] {
        for (size_t i = 0; i < std::size(RANKS); i++)
            if (RANKS[i].id != int32_t(i) + 1) return false;
        return true;
    }(),
    "RANKS must be ordered by id, starting at 1");

}  // namespace hotel
