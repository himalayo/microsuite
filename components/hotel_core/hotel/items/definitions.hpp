// Furniture definitions: what every item of one kind shares (Arcturus's Item, a row of items_base). They live in Redis, loaded
// from the database by scripts/load_furniture.py, as the database has them:
//   furni:<id>       hash, a field per items_base column but id: sprite_id, public_name, item_name, type, width, length,
//                    stack_height, allow_stack, ..., interaction_type, interaction_modes_count, vending_ids, multiheight,
//                    customparams, effect_id_male, effect_id_female, clothing_on_walk (FIELDS below)
//   furni:by_name    hash item_name -> id; the lowest id, where a name is used twice
// What a value means is decided here, as Arcturus's Item reads its row (ItemDefinition::parse), so Redis keeps the database's
// values and the loader only leaves out the rows Arcturus could not load.
//
// The hotel keeps a definition only while something holds it (an item in an inventory or a room, later), through the
// DefinitionStore's cache: one copy of each, shared, and fetched from Redis when nothing has it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/redis.hpp"
#include "core/resp.hpp"

namespace hotel::items {

class Interaction;

// Arcturus's FurnitureType: the database's type, one letter in any case. Anything else is Floor, as in Arcturus.
enum class FurnitureType : char {
    Floor = 'S',
    Wall = 'I',
    Effect = 'E',
    Badge = 'B',
    Robot = 'R',
    HabboClub = 'H',
    Pet = 'P',
};

// furni:<id>'s fields, in the order definition_query asks for them.
constexpr std::array<std::string_view, 24> FIELDS = {
    "sprite_id", "public_name", "item_name", "type", "width", "length", "stack_height",
    "allow_stack", "allow_sit", "allow_lay", "allow_walk", "allow_gift", "allow_trade", "allow_recycle", "allow_marketplace_sell",
    "allow_inventory_stack", "interaction_type", "interaction_modes_count", "vending_ids", "multiheight", "customparams",
    "effect_id_male", "effect_id_female", "clothing_on_walk",
};

inline std::string definition_key(int32_t id) { return "furni:" + std::to_string(id); }

// The command for one definition: its reply has a value per field of FIELDS, all nil when there is no such definition.
core::redis::Command definition_query(int32_t id);

class ItemDefinition {
public:
    // The definition from definition_query's reply, read as Arcturus's Item reads its row; nullptr when the reply is not one
    // (is_unknown tells an id with no definition from a malformed one):
    //   - numbers are decimal; width, length, interaction_modes_count and the effects must fit an int16 (Arcturus's shorts)
    //   - the allow_ flags are true when not 0 (the database has a 2 here and there)
    //   - a stack_height of 0 is 0.000001, as in Arcturus, so a 0 still has a height
    //   - interaction_type is in lower case, as Arcturus looks it up; one Arcturus does not know is still kept by name
    //   - vending_ids: item ids separated by ',' or ';', spaces ignored, trailing empty ones dropped (Java's split); empty, none
    //   - multiheight: heights separated by ';', spaces around each ignored, trailing empty ones dropped; without a ';' there are
    //     none, so "0" and "1.5" give none, as in Arcturus
    // A number that does not parse fails the whole definition, as an exception fails the row in Arcturus. Unlike Java's
    // parseDouble, NaN, the infinities and a 'd' or 'f' suffix are refused.
    static std::shared_ptr<const ItemDefinition> parse(int32_t id, const core::resp::Reply& reply);
    // True when the reply is definition_query's for an id with no definition: an array of FIELDS.size() nils.
    static bool is_unknown(const core::resp::Reply& reply);

    int32_t id() const { return id_; }
    int32_t sprite_id() const { return sprite_id_; }
    const std::string& name() const { return name_; }              // item_name: what the client knows it by
    const std::string& public_name() const { return public_name_; }
    FurnitureType type() const { return type_; }
    int32_t width() const { return width_; }
    int32_t length() const { return length_; }
    double height() const { return height_; }  // stack_height
    bool allow_stack() const { return allow_stack_; }
    bool allow_sit() const { return allow_sit_; }
    bool allow_lay() const { return allow_lay_; }
    bool allow_walk() const { return allow_walk_; }
    bool allow_gift() const { return allow_gift_; }
    bool allow_trade() const { return allow_trade_; }
    bool allow_recycle() const { return allow_recycle_; }
    bool allow_marketplace() const { return allow_marketplace_; }
    bool allow_inventory_stack() const { return allow_inventory_stack_; }
    const std::string& interaction() const { return interaction_; }
    // What items of this kind do, by their interaction type (hotel/items/interaction.hpp).
    const Interaction& interaction_traits() const { return *interaction_traits_; }
    int32_t state_count() const { return state_count_; }  // interaction_modes_count
    const std::vector<int32_t>& vending_ids() const { return vending_ids_; }
    const std::vector<double>& multi_heights() const { return multi_heights_; }
    const std::string& custom_params() const { return custom_params_; }
    int32_t effect_male() const { return effect_male_; }
    int32_t effect_female() const { return effect_female_; }
    const std::string& clothing_on_walk() const { return clothing_on_walk_; }

private:
    int32_t id_ = 0;
    int32_t sprite_id_ = 0;
    std::string name_;
    std::string public_name_;
    FurnitureType type_ = FurnitureType::Floor;
    int32_t width_ = 1, length_ = 1;
    double height_ = 0;
    bool allow_stack_ = false, allow_sit_ = false, allow_lay_ = false, allow_walk_ = false, allow_gift_ = false,
         allow_trade_ = false, allow_recycle_ = false, allow_marketplace_ = false, allow_inventory_stack_ = false;
    std::string interaction_;
    const Interaction* interaction_traits_ = nullptr;  // never null once parsed
    int32_t state_count_ = 0;
    std::vector<int32_t> vending_ids_;
    std::vector<double> multi_heights_;
    std::string custom_params_;
    int32_t effect_male_ = 0, effect_female_ = 0;
    std::string clothing_on_walk_;
};

using Definition = std::shared_ptr<const ItemDefinition>;

// The definitions the hotel holds, one copy of each, while something holds it.
class DefinitionStore {
public:
    // definitions has one entry per id asked for, in the same order: the definition, or nullptr when Redis has none for that id,
    // or a malformed one (logged). ok is false when Redis could not be reached: then only those that were cached are there.
    using Done = std::function<void(bool ok, std::vector<Definition>& definitions)>;

    // The cached definition, while something holds it; nullptr otherwise.
    Definition find(int32_t id) const;

    // Looks the ids up: those in the cache straight away, the others in Redis, in one pipeline, and caches what comes back. done
    // runs on the game thread once all are there, before fetch returns when all were cached (or ids is empty). False, without
    // calling done, when the Redis queue is full.
    bool fetch(std::vector<int32_t> ids, Done done);

    // Caches the definition, unless one for its id is cached already: then that one, which everything else holds, is returned.
    Definition cache(Definition definition);

    size_t cached() const;  // definitions held now

private:
    std::unordered_map<int32_t, std::weak_ptr<const ItemDefinition>> cache_;
    size_t sweep_at_ = 64;  // the size at which the expired entries are next dropped
};

}  // namespace hotel::items
