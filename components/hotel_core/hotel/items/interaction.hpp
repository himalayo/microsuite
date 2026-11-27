// What an item does by its interaction type (items_base.interaction_type), as Arcturus's HabboItem subclasses do: one Interaction
// per type, which every definition of that type points at (ItemDefinition::interaction_traits).
//
// An Interaction answers only what the room asks of any item while it lays out, shows or walks over furniture: the data the client
// gets, whether it can be used, how high it is, whether it can be walked on, stood on or picked up, and whether a click steps its
// state. What an item does when something happens (it is clicked, the room ticks, a packet of its own arrives) is up to its module in
// hotel/items/interactions/, which listens on the hotel's events (hotel/events.hpp) and handles its own packets: the room code never
// names an interaction.
//
// Interactions hold no state: an item's state is its RoomItem (extradata, ticks).
#pragma once

#include <cstdint>
#include <string_view>

namespace hotel {
struct RoomItem;
class Writer;
}  // namespace hotel

namespace hotel::items {

// What an item does to the height things stack at on its tiles.
enum class StackRole : uint8_t {
    None,
    Helper,     // InteractionStackHelper: things stack at its own height, whatever is under it
    WalkMagic,  // InteractionTileWalkMagic: as a helper, and units walk at its height too
};

class Interaction {
public:
    constexpr Interaction() = default;
    Interaction(const Interaction&) = delete;
    Interaction& operator=(const Interaction&) = delete;

    // serializeExtradata: the int that tells the client how the data is laid out, plus limited (256 for a limited item, else 0),
    // then the data. The limited numbers after it are the caller's. By default: a string, the extradata. From the extradata alone,
    // so that an item is shown alike in a room and in an inventory.
    virtual void write_data(Writer& w, std::string_view extradata, int32_t limited) const;
    // The data the wall item lists write (serializeWallData): the extradata by default.
    virtual std::string_view wall_data(const RoomItem& item) const;
    // isUsable: by default, more than one state.
    virtual bool usable(const RoomItem& item) const;
    // What the floor item lists write for it (2 for teleports, switches and the like); usable by default.
    virtual int32_t floor_usage(const RoomItem& item) const { return usable(item) ? 1 : 0; }
    // The int the floor item data has before the data: a song disk's song, a gift's wrapping; else 1, or 0 in an update. The
    // inventory writes it too (the update's, never).
    virtual int32_t floor_extra(std::string_view /*extradata*/, bool update) const { return update ? 0 : 1; }
    // Whether the floor data gives "1.0" as its height, whatever it is (trophies, crackables).
    virtual bool fixed_height_text() const { return false; }
    // Item.getCurrentHeight: the definition's height by default.
    virtual double height(const RoomItem& item) const;
    // isWalkable: the definition's allow_walk by default.
    virtual bool walkable(const RoomItem& item) const;
    virtual StackRole stack_role() const { return StackRole::None; }
    // Whether it is, or comes from, Arcturus's InteractionDefault, whose onClick steps the state on (hotel/items/interactions/
    // default.cpp). The others do what their module does, or nothing.
    virtual bool steps_on_click() const { return true; }
    // Whether PickupObject takes it back to the inventory (stickies are thrown away instead).
    virtual bool can_pick_up() const { return true; }
    // Whether RoomPlaceItem puts it down (stickies go up by a packet of their own).
    virtual bool placeable() const { return true; }
};

// Arcturus's isUsable, as most interactions answer it.
enum class Usable : uint8_t { ByStates, Always, Never };

// An Interaction that differs from the ordinary one only in these: what most of Arcturus's interaction classes are, as far as the room
// can tell, and the base of those that do more.
class Flagged : public Interaction {
public:
    struct Flags {
        Usable usable = Usable::ByStates;
        bool usage_two = false;  // the floor lists write 2 (Arcturus's teleports, switches, vending machines, ...)
        bool steps_on_click = true;
        bool fixed_height_text = false;
        bool can_pick_up = true;
        bool placeable = true;
    };
    constexpr explicit Flagged(Flags flags) : flags_(flags) {}

    bool usable(const RoomItem& item) const override;
    int32_t floor_usage(const RoomItem& item) const override { return flags_.usage_two ? 2 : Interaction::floor_usage(item); }
    bool fixed_height_text() const override { return flags_.fixed_height_text; }
    bool steps_on_click() const override { return flags_.steps_on_click; }
    bool can_pick_up() const override { return flags_.can_pick_up; }
    bool placeable() const override { return flags_.placeable; }

private:
    Flags flags_;
};

// The Interaction for an interaction type (lower case, as the definition has it): an ordinary one, stepping its state when clicked,
// for a type nothing here knows.
const Interaction& interaction_for(std::string_view type);

}  // namespace hotel::items
