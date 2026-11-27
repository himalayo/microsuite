// Outgoing packets about the inventory: effects, clothing, badges, furniture and new items.
#pragma once

#include <charconv>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "core/clock.hpp"
#include "hotel/inventory/badges.hpp"
#include "hotel/inventory/effects.hpp"
#include "hotel/inventory/items.hpp"
#include "hotel/items/definitions.hpp"
#include "hotel/items/interaction.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/users/users.hpp"

namespace hotel::items::interactions {
const Interaction& song_disk();  // hotel/items/interactions/interactions.hpp
}

namespace hotel {

// [int32 user id][int32 n]([int32 slot][str code])*: Arcturus's UserBadgesComposer.
class UserBadgesComposer : public Composer {
public:
    UserBadgesComposer(int32_t user_id, std::span<const inventory::Badge* const> badges)
        : Composer(packets::out::USER_BADGES), user_id_(user_id), badges_(badges.begin(), badges.end()) {}

protected:
    void body(Writer& w) const override {
        w.i32(user_id_).i32(int32_t(badges_.size()));
        for (const inventory::Badge* b : badges_) w.i32(b->slot).str(b->code);
    }

private:
    int32_t user_id_;
    std::vector<const inventory::Badge*> badges_;
};


class UserEffectsListComposer : public Composer {
public:
    UserEffectsListComposer(std::span<const inventory::UserEffect> effects)
        : Composer(packets::out::USER_EFFECTS_LIST), effects_(effects) {}
protected:
    void body(Writer& w) const override {
        if (effects_.empty()) {
            w.i32(0);
            return;
        }
        const int64_t now_s = core::now_us() / core::US_PER_S;
        w.i32(int32_t(effects_.size()));
        for (const inventory::UserEffect& eff : effects_) {
            // Those left besides the one in use, and that one's seconds left.
            w.i32(eff.effect)
                .i32(0)
                .i32(eff.permanent() ? std::numeric_limits<int32_t>::max() : eff.duration)
                .i32(eff.permanent() ? 0 : eff.total - (eff.activated() ? 1 : 0))
                .i32(eff.permanent() || !eff.activated() ? 0 : int32_t(inventory::UserEffectComponent::seconds_left(eff, now_s)))
                .boolean(eff.permanent());
        }
    }
private:
    std::span<const inventory::UserEffect> effects_;
};

// The figure sets the user may wear, and the names of the clothing they came from.
class UserClothesComposer : public Composer {
public:
    UserClothesComposer(std::span<const int32_t> set_ids, std::span<const std::string> names)
        : Composer(packets::out::USER_CLOTHES), set_ids_(set_ids), names_(names) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(set_ids_.size()));
        for (int32_t id : set_ids_) w.i32(id);
        w.i32(int32_t(names_.size()));
        for (const std::string& name : names_) w.str(name);
    }
private:
    std::span<const int32_t> set_ids_;
    std::span<const std::string> names_;
};

// [int32 badge id][str badge code]: a badge the user did not have.
class AddUserBadgeComposer : public Composer {
public:
    explicit AddUserBadgeComposer(const inventory::Badge& b) : AddUserBadgeComposer(b.id, b.code) {}
    AddUserBadgeComposer(int32_t id, std::string_view code) : Composer(packets::out::ADD_USER_BADGE), id_(id), code_(code) {}

protected:
    void body(Writer& w) const override { w.i32(id_).str(code_); }

private:
    int32_t id_;
    std::string code_;
};

// Items to mark as new in the inventory: [int32 1][int32 category][int32 n][n x int32 id], for items of one category.
class AddHabboItemComposer : public Composer {
public:
    static constexpr int32_t CATEGORY_FURNI = 1;  // Arcturus's OWNED_FURNI
    static constexpr int32_t CATEGORY_BADGE = 4;

    AddHabboItemComposer(int32_t category, int32_t id) : AddHabboItemComposer(category, std::span<const int32_t>(&id, 1)) {}
    AddHabboItemComposer(int32_t category, std::span<const int32_t> ids)
        : Composer(packets::out::ADD_HABBO_ITEM), category_(category), ids_(ids.begin(), ids.end()) {}

protected:
    void body(Writer& w) const override {
        w.i32(1).i32(category_).i32(int32_t(ids_.size()));
        for (int32_t id : ids_) w.i32(id);
    }

private:
    int32_t category_;
    std::vector<int32_t> ids_;
};

// No body: the client asks for its furniture again (RequestInventoryItems), as Arcturus's InventoryRefreshComposer.
class InventoryRefreshComposer : public Composer {
public:
    InventoryRefreshComposer() : Composer(packets::out::INVENTORY_REFRESH) {}
};

// Arcturus's serializeExtradata of an item out of a room: its interaction's data, then a limited item's numbers.
inline void write_item_data(Writer& w, const inventory::Item& item, const items::ItemDefinition& d) {
    d.interaction_traits().write_data(w, item.extradata, item.limited() ? 256 : 0);
    if (item.limited()) w.i32(item.limited_number).i32(item.limited_stack);
}

// One item of the inventory, with its definition.
struct InventoryEntry {
    const inventory::Item* item;
    const items::ItemDefinition* definition;
};

// One fragment of the user's furniture, as Arcturus's InventoryItemsComposer: [int32 total fragments][int32 this fragment, from 0]
// [int32 n] then each item. Items are written as Arcturus writes an InteractionDefault's; the interactions that write their state
// in their own way (gifts, trophies, mannequins...) are not told apart yet.
class InventoryItemsComposer : public Composer {
public:
    InventoryItemsComposer(int32_t total_fragments, int32_t fragment, std::span<const InventoryEntry> entries)
        : Composer(packets::out::INVENTORY_ITEMS), total_(total_fragments), fragment_(fragment), entries_(entries) {}

    // The bytes one item takes here, near enough to cut the inventory into fragments that fit a packet.
    static size_t estimate(const inventory::Item& item) { return 64 + item.extradata.size(); }

protected:
    void body(Writer& w) const override {
        w.i32(total_).i32(fragment_).i32(int32_t(entries_.size()));
        for (const InventoryEntry& e : entries_) write(w, *e.item, *e.definition);
    }

private:
    static void write(Writer& w, const inventory::Item& item, const items::ItemDefinition& d) {
        const std::string& name = d.name();
        const char type = char(d.type());  // the letter: "S", "I"...
        w.i32(item.from_gift ? -item.id : item.id).str(std::string_view(&type, 1)).i32(item.id).i32(d.sprite_id());
        // Wallpaper, floors, landscapes, posters and song disks: a category, then their state as a plain string.
        int32_t category = 0;
        if (name == "landscape") category = 4;
        else if (name == "floor") category = 3;
        else if (name == "wallpaper") category = 2;
        else if (name == "poster") category = 6;
        else if (name == "song_disk") category = 8;
        if (category) {
            w.i32(category).i32(0).str(item.extradata);
        } else {
            // A gift's first int is its wrapping (Arcturus's colour * 1000 + ribbon), as the floor's int after the data is.
            w.i32(name == "gnome_box" ? 13 : d.interaction_traits().floor_extra(item.extradata, false));
            write_item_data(w, item, d);
        }
        w.boolean(d.allow_recycle()).boolean(d.allow_trade()).boolean(!item.limited() && d.allow_inventory_stack());
        w.boolean(d.allow_marketplace()).i32(-1).boolean(true).i32(-1);
        if (d.type() == items::FurnitureType::Floor) {
            w.str("");
            // A song_disk's song (Arcturus goes by the name: its extradata's last line), a gift's wrapping, else 1.
            const items::Interaction& traits = name == "song_disk" ? items::interactions::song_disk() : d.interaction_traits();
            w.i32(traits.floor_extra(item.extradata, false));
        }
    }

    int32_t total_;
    int32_t fragment_;
    std::span<const InventoryEntry> entries_;
};

// [int32 effect]: Arcturus's EffectsListRemoveComposer, an effect activated with none left.
class EffectsListRemoveComposer : public Composer {
public:
    explicit EffectsListRemoveComposer(int32_t effect_id) : Composer(packets::out::EFFECTS_LIST_REMOVE), effect_id_(effect_id) {}
protected:
    void body(Writer& w) const override { w.i32(effect_id_); }
private:
    int32_t effect_id_;
};

// [int32 effect][int32 duration][bool permanent]: Arcturus's EffectsListEffectEnableComposer, the effect now worn. Arcturus sends
// its HabboEffect.enabled where Nitro reads whether it is permanent, which only its rank effects set: here, whether it is.
class EffectActivatedComposer : public Composer {
public:
    explicit EffectActivatedComposer(const inventory::UserEffect& e) : Composer(packets::out::EFFECT_ACTIVATED), effect_(e) {}
protected:
    void body(Writer& w) const override { w.i32(effect_.effect).i32(effect_.duration).boolean(effect_.permanent()); }
private:
    const inventory::UserEffect& effect_;
};

class EffectsListAddComposer : public Composer {
public:
    EffectsListAddComposer(int32_t effect_id, int32_t duration)
        : Composer(packets::out::EFFECTS_LIST_ADD), effect_id_(effect_id), duration_(duration) {}
protected:
    void body(Writer& w) const override {
        w.i32(effect_id_).i32(0).i32(duration_ > 0 ? duration_ : std::numeric_limits<int32_t>::max()).boolean(duration_ <= 0);
    }
private:
    int32_t effect_id_ = 0;
    int32_t duration_ = 86400;
};

}  // namespace hotel
