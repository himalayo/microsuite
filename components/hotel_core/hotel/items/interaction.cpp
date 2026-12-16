#include "hotel/items/interaction.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "hotel/items/interactions/interactions.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel::items {

void Interaction::write_data(Writer& w, std::string_view extradata, int32_t limited) const { w.i32(limited).str(extradata); }

std::string_view Interaction::wall_data(const RoomItem& item) const { return item.extradata; }

bool Interaction::usable(const RoomItem& item) const { return item.definition->state_count() > 1; }

double Interaction::height(const RoomItem& item) const { return item.definition->height(); }

bool Interaction::walkable(const RoomItem& item) const { return item.definition->allow_walk(); }

bool Flagged::usable(const RoomItem& item) const {
    switch (flags_.usable) {
        case Usable::Always: return true;
        case Usable::Never: return false;
        case Usable::ByStates: break;
    }
    return Interaction::usable(item);
}

namespace {

// The ordinary item: InteractionDefault, and what Arcturus knows by no other name.
constexpr Flagged ORDINARY{{}};
// Its own class, not InteractionDefault, with nothing the room sees: clicking does nothing here.
constexpr Flagged OTHER{{.steps_on_click = false}};
constexpr Flagged ALWAYS_USABLE{{.usable = Usable::Always, .steps_on_click = false}};  // wired (hotel/wired/ opens them)
constexpr Flagged ALWAYS_USABLE_OTHER{{.usable = Usable::Always, .steps_on_click = false}};  // gates, cannons, ...
constexpr Flagged NEVER_USABLE{{.usable = Usable::Never}};                                  // effect tiles
constexpr Flagged NEVER_USABLE_OTHER{{.usable = Usable::Never, .steps_on_click = false}};    // pyramids
constexpr Flagged TELEPORT_LIKE{{.usable = Usable::Always, .usage_two = true, .steps_on_click = false}};
constexpr Flagged SWITCH_LIKE{{.usable = Usable::Always, .usage_two = true}};
constexpr Flagged USAGE_TWO_OTHER{{.usage_two = true, .steps_on_click = false}};  // information terminals, puzzle boxes
constexpr Flagged TROPHY{{.fixed_height_text = true}};
constexpr Flagged CRACKABLE{{.usable = Usable::Never, .steps_on_click = false, .fixed_height_text = true}};

using Entry = std::pair<std::string_view, const Interaction*>;

// By name, sorted (std::ranges::sort below). Modules' Interactions are looked up once, the first time.
std::vector<Entry> build_table() {
    std::vector<Entry> t = {
        // modules
        {"dice", &interactions::dice()},
        {"colorwheel", &interactions::color_wheel()},
        {"stack_helper", &interactions::stack_helper()},
        {"tile_walkmagic", &interactions::walk_magic()},
        {"multiheight", &interactions::multi_height()},
        {"background_toner", &interactions::background_toner()},
        {"mannequin", &interactions::mannequin()},
        {"football_gate", &interactions::football_gate()},
        {"ads_bg", &interactions::room_ads()},
        {"love_lock", &interactions::love_lock()},
        {"clothing", &interactions::clothing()},
        {"dimmer", &interactions::dimmer()},
        {"postit", &interactions::postit()},
        {"rentable_space", &interactions::rentable_space()},
        {"musicdisc", &interactions::song_disk()},
        {"gift", &interactions::gift()},
        {"jukebox", &interactions::jukebox()},
        {"vendingmachine", &interactions::vending_machine()},
        {"vendingmachine_no_sides", &interactions::vending_machine_no_sides()},
        {"youtube", &interactions::youtube_tv()},
        // only flags
        {"gate", &ALWAYS_USABLE_OTHER},
        {"cannon", &ALWAYS_USABLE_OTHER},
        {"crackable_monster", &ALWAYS_USABLE_OTHER},
        {"wf_highscore", &ALWAYS_USABLE_OTHER},
        {"teleport", &TELEPORT_LIKE},
        {"teleporttile", &TELEPORT_LIKE},
        {"switch", &SWITCH_LIKE},
        {"switch_remote_control", &SWITCH_LIKE},
        {"information_terminal", &USAGE_TWO_OTHER},
        {"puzzle_box", &USAGE_TWO_OTHER},
        {"pyramid", &NEVER_USABLE_OTHER},
        {"effect_tile", &NEVER_USABLE},
        {"effect_tile_group", &NEVER_USABLE},
        {"trophy", &TROPHY},
        {"crackable", &CRACKABLE},
    };
    // Arcturus's own classes that the room sees as ordinary but for their clicks.
    for (const std::string_view name :
         {"badge_display", "crackable_master", "nest", "breeding_nest", "obstacle", "monsterplant_seed", "hopper",
          "costume_hopper", "club_hopper", "club_teleporttile", "onewaygate", "roller", "water_item", "tile_fxprovider_nfs",
          "mutearea", "buildarea", "external_image", "blackhole", "effect_vendingmachine",
          "effect_vendingmachine_no_sides", "snowboard_slope", "crackable_subscription_box", "game_timer", "vote_counter"})
        t.emplace_back(name, &OTHER);
    std::ranges::sort(t, {}, &Entry::first);
    return t;
}

// Types known by how they start: the games' furniture, and wired.
constexpr std::array<Entry, 9> PREFIXES = {{
    {"battlebanzai_", &OTHER},
    {"freeze_", &OTHER},
    {"icetag_", &OTHER},
    {"bunnyrun_", &OTHER},
    {"rollerskate_", &OTHER},
    {"football_counter_", &OTHER},
    {"football_goal_", &OTHER},
    {"wf_", &ALWAYS_USABLE},
    {"", &ORDINARY},
}};

}  // namespace

const Interaction& interaction_for(std::string_view type) {
    static const std::vector<Entry> table = build_table();
    const auto it = std::ranges::lower_bound(table, type, {}, &Entry::first);
    if (it != table.end() && it->first == type) return *it->second;
    for (const auto& [prefix, interaction] : PREFIXES)
        if (type.starts_with(prefix)) return *interaction;
    return ORDINARY;
}

void listen(RoomEvents& events) {
    interactions::listen_default(events);
    interactions::listen_dice(events);
    interactions::listen_decor(events);
    interactions::listen_rentable(events);
    interactions::listen_gifts(events);
    interactions::listen_jukebox(events);
    interactions::listen_vending(events);
}

}  // namespace hotel::items
