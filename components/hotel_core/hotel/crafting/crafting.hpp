// Crafting (Arcturus's CraftingManager and crafting events): an altar in a room turns furniture from the user's inventory into other
// furniture, by its recipes. The altars' recipes are in Redis (scripts/load_crafting.py); a secret recipe is shown only to a user who
// has crafted it once (User::crafting_recipes, Arcturus's users_recipes). A limited recipe makes only so many, counted in Redis's
// crafting:remaining.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hotel {

struct Hotel;
struct Connection;
class Reader;
class Router;

namespace crafting {

struct Ingredient {
    int32_t definition_id = 0;
    std::string name;
    int32_t amount = 0;
};

// A crafting:altar:<definition> line.
struct Recipe {
    int32_t id = 0;
    std::string name;
    int32_t reward_id = 0;
    std::string reward_name;
    bool secret = false, limited = false;
    std::string achievement;  // progressed by crafting it, when not empty
    std::vector<Ingredient> ingredients;

    static std::optional<Recipe> parse(std::string_view line);
};

}  // namespace crafting

// [int32 altar]: CraftableProducts, the altar's recipes the user may see, and every furniture its recipes take.
bool on_craftable_products(Hotel& h, Connection& c, Reader& r);

// [str recipe]: CraftingRecipe, the furniture the recipe (of any altar) takes, or LimitedSoldOut for a limited one all made.
bool on_crafting_recipe(Hotel& h, Connection& c, Reader& r);

// [int32 altar][str recipe]: crafts the altar's recipe from the user's inventory: the ingredients go and the reward comes
// (CraftingResult, then the inventory's changes), its achievement and Atcg progressed. CraftingResult(false) for a recipe the altar
// does not have, or no room in the inventory; nothing when an ingredient is missing.
bool on_craft(Hotel& h, Connection& c, Reader& r);

// [int32 altar][int32 count][int32 item]...: CraftingRecipesAvailable, how many of the altar's recipes the items could still go into
// (their furniture each in a recipe, no more of it than the recipe takes), the user's known ones not counted; and whether they make
// one exactly. Nothing when the items are a recipe the user knows already.
bool on_crafting_recipes_available(Hotel& h, Connection& c, Reader& r);

// [int32 altar][int32 count][int32 item]...: crafts whatever recipe of the altar the items are (each of its ingredients, so many),
// the items given all going; a recipe found so is known to the user from then on (AtcgSecret).
bool on_craft_secret(Hotel& h, Connection& c, Reader& r);

void route_crafting(Router& router);

}  // namespace hotel
