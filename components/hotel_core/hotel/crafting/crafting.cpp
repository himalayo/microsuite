#include "hotel/crafting/crafting.hpp"

#include <algorithm>
#include <charconv>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <system_error>
#include <utility>

#include "core/redis.hpp"
#include "hotel/catalog/catalog.hpp"
#include "hotel/catalog/composers.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/furniture.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

using crafting::Ingredient;
using crafting::Recipe;
using core::resp::Reply;

const char* TAG = "crafting";
constexpr const char* RECIPES_KEY = "crafting:recipes";
constexpr const char* REMAINING_KEY = "crafting:remaining";
constexpr int32_t MAX_ITEMS_GIVEN = 100;  // items one packet names at most; more is refused

std::string altar_key(int32_t definition_id) { return "crafting:altar:" + std::to_string(definition_id); }

bool number(std::string_view s, int32_t& out) {
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && end == s.data() + s.size();
}

// ---- composers ----

class CraftableProductsComposer : public Composer {
public:
    CraftableProductsComposer(std::span<const Recipe* const> recipes, std::span<const std::string* const> ingredients)
        : Composer(packets::out::CRAFTABLE_PRODUCTS), recipes_(recipes), ingredients_(ingredients) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(recipes_.size()));
        for (const Recipe* r : recipes_) w.str(r->name).str(r->reward_name);
        w.i32(int32_t(ingredients_.size()));
        for (const std::string* name : ingredients_) w.str(*name);
    }
private:
    std::span<const Recipe* const> recipes_;
    std::span<const std::string* const> ingredients_;
};

class CraftingRecipeComposer : public Composer {
public:
    explicit CraftingRecipeComposer(const Recipe& r) : Composer(packets::out::CRAFTING_RECIPE), r_(r) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(r_.ingredients.size()));
        for (const Ingredient& i : r_.ingredients) w.i32(i.amount).str(i.name);
    }
private:
    const Recipe& r_;
};

// Whether crafting worked, and what was crafted (Arcturus's CraftingResultComposer).
class CraftingResultComposer : public Composer {
public:
    explicit CraftingResultComposer(const Recipe* r) : Composer(packets::out::CRAFTING_RESULT), r_(r) {}
protected:
    void body(Writer& w) const override {
        w.boolean(r_ != nullptr);
        if (r_) w.str(r_->name).str(r_->reward_name);
    }
private:
    const Recipe* r_;
};

class CraftingRecipesAvailableComposer : public Composer {
public:
    CraftingRecipesAvailableComposer(int32_t count, bool found)
        : Composer(packets::out::CRAFTING_RECIPES_AVAILABLE), count_(count), found_(found) {}
protected:
    void body(Writer& w) const override { w.i32((found_ ? -1 : 0) + count_).boolean(found_); }
private:
    int32_t count_;
    bool found_;
};

// ---- an altar ----

// An altar's recipes, and how many more each limited one makes (crafting:remaining).
struct Altar {
    std::vector<Recipe> recipes;
    std::map<int32_t, int32_t> remaining;

    // CraftingRecipe.canBeCrafted.
    bool can_make(const Recipe& r) const {
        if (!r.limited) return true;
        const auto it = remaining.find(r.id);
        return it != remaining.end() && it->second > 0;
    }
};

// How many of each furniture some items are: definition -> count.
using Amounts = std::map<int32_t, int32_t>;

bool knows(const User& u, int32_t recipe_id) { return std::ranges::find(u.crafting_recipes, recipe_id) != u.crafting_recipes.end(); }

// CraftingAltar.getRecipe(items): the first recipe every ingredient of which the items have exactly so many of (more furniture
// besides does not matter).
const Recipe* recipe_of(const Altar& altar, const Amounts& items) {
    for (const Recipe& r : altar.recipes)
        if (std::ranges::all_of(r.ingredients, [&items](const Ingredient& i) {
                const auto it = items.find(i.definition_id);
                return it != items.end() && it->second == i.amount;
            }))
            return &r;
    return nullptr;
}

std::map<int32_t, int32_t> read_remaining(const Reply& hash) {
    std::map<int32_t, int32_t> out;
    for (size_t i = 0; i + 1 < hash.items.size(); i += 2)
        if (int32_t id = 0, n = 0; number(hash.items[i].str, id) && number(hash.items[i + 1].str, n)) out[id] = n;
    return out;
}

// The altar the item of the user's room is, from Redis: done(h, user, altar); no recipes when the item is no altar. Nothing when
// the item is not in the room, or Redis cannot answer.
using AltarDone = std::function<void(Hotel&, User&, const Altar&)>;
void with_altar(Hotel& h, User& user, int32_t item_id, AltarDone done) {
    RoomItem* item = user.room ? find_item(*user.room, item_id) : nullptr;
    if (!item) return;
    const core::redis::Command recipes = {"LRANGE", altar_key(item->definition_id), "0", "-1"};
    const core::redis::Command remaining = {"HGETALL", REMAINING_KEY};
    query_for(h, user, {recipes, remaining}, [done](Hotel& h, User& u, core::redis::Result& res) {
        if (!res.ok) return;
        Altar altar;
        for (const Reply& line : res.replies[0].items)
            if (auto r = line.is_bulk() ? Recipe::parse(line.str) : std::nullopt) {
                altar.recipes.push_back(std::move(*r));
            } else {
                LOGW(TAG, "a crafting:altar line is no recipe");
            }
        altar.remaining = read_remaining(res.replies[1]);
        done(h, u, altar);
    });
}

// The reward made, the items used going (Arcturus's CraftingCraftItemEvent and CraftingCraftSecretEvent): CraftingResult, the
// reward added, the items removed. A recipe found by its ingredients (secret) is known to the user from then on. False when the
// inventory has no room.
bool make(Hotel& h, User& u, const Recipe& r, std::span<const int32_t> used, bool secret) {
    const inventory::Item* reward = u.inventory.items.add(r.reward_id);
    if (!reward) return false;
    const int32_t reward_id = reward->id;
    if (r.limited) core::redis::query({{"HINCRBY", REMAINING_KEY, std::to_string(r.id), "-1"}}, [](core::redis::Result&) {});
    if (!r.achievement.empty()) progress_achievement_named(h, u, r.achievement, 1);
    send_to(u, CraftingResultComposer{&r});
    if (secret && !knows(u, r.id)) {
        u.crafting_recipes.push_back(r.id);
        progress_achievement_named(h, u, "AtcgSecret", 1);
    }
    if (!secret) progress_achievement_named(h, u, "Atcg", 1);
    for (const int32_t id : used) {
        u.inventory.items.remove(id);
        send_to(u, InventoryItemRemovedComposer{id});
    }
    u.mark_saved();
    notify_new_items(u, std::span<const int32_t>{&reward_id, 1});
    return true;
}

// The items with those ids counted by furniture, each item once (an id and its negation are the same item): false when one is not
// in the user's inventory (any more).
bool count_items(const User& u, std::span<const int32_t> ids, Amounts& amounts) {
    amounts.clear();
    std::vector<int32_t> seen;
    for (const int32_t id : ids) {
        const inventory::Item* item = u.inventory.items.find(id);
        if (!item) return false;
        if (std::ranges::find(seen, item->id) != seen.end()) continue;
        seen.push_back(item->id);
        amounts[item->definition_id]++;
    }
    return true;
}

// [int32 count][int32 item]...: the items' ids, each once. Arcturus counts an item named twice twice, so one chair named twice
// made a recipe of two chairs, and only that one went.
bool read_items(Reader& r, std::vector<int32_t>& ids) {
    const int32_t count = r.i32();
    if (!r.ok() || count < 0 || count > MAX_ITEMS_GIVEN) return false;
    for (int32_t i = 0; i < count; i++) {
        const int32_t id = r.i32();
        if (std::ranges::find(ids, id) == ids.end()) ids.push_back(id);
    }
    return r.ok();
}

}  // namespace

std::optional<Recipe> crafting::Recipe::parse(std::string_view line) {
    catalog::Fields f(line);
    Recipe r;
    if (!number(f.next(), r.id)) return std::nullopt;
    r.name = f.next();
    if (!number(f.next(), r.reward_id)) return std::nullopt;
    r.reward_name = f.next();
    r.secret = f.next() == "1";
    r.limited = f.next() == "1";
    r.achievement = f.next();
    const std::string_view ingredients = f.next();
    if (!f.done()) return std::nullopt;
    for (const std::string_view part : catalog::java_split(ingredients, ",")) {
        const size_t a = part.find(':'), b = part.rfind(':');
        Ingredient i;
        if (a == b || !number(part.substr(0, a), i.definition_id) || !number(part.substr(b + 1), i.amount)) return std::nullopt;
        i.name = part.substr(a + 1, b - a - 1);
        r.ingredients.push_back(std::move(i));
    }
    return r;
}

bool on_craftable_products(Hotel& h, Connection& c, Reader& r) {
    const int32_t item_id = r.i32();
    if (!r.ok()) return false;
    with_altar(h, *c.user, item_id, [](Hotel&, User& u, const Altar& altar) {
        if (altar.recipes.empty()) return;
        std::vector<const Recipe*> shown;
        std::vector<const std::string*> ingredients;
        std::vector<int32_t> seen;
        for (const Recipe& rec : altar.recipes) {
            if (!rec.secret || knows(u, rec.id)) shown.push_back(&rec);
            for (const Ingredient& i : rec.ingredients)
                if (std::ranges::find(seen, i.definition_id) == seen.end()) {
                    seen.push_back(i.definition_id);
                    ingredients.push_back(&i.name);
                }
        }
        send_to(u, CraftableProductsComposer{shown, ingredients});
    });
    return true;
}

bool on_crafting_recipe(Hotel& h, Connection& c, Reader& r) {
    const std::string name(r.str());
    if (!r.ok()) return false;
    query_for(h, *c.user, {{"HGET", RECIPES_KEY, name}, {"HGETALL", REMAINING_KEY}}, [](Hotel&, User& u, core::redis::Result& res) {
        if (!res.ok || !res.replies[0].is_bulk()) return;
        const std::optional<Recipe> rec = Recipe::parse(res.replies[0].str);
        if (!rec) return LOGW(TAG, "crafting:recipes has a line that is no recipe");
        const Altar left{{}, read_remaining(res.replies[1])};
        if (!left.can_make(*rec)) return send_to(u, AlertLimitedSoldOutComposer{});
        send_to(u, CraftingRecipeComposer{*rec});
    });
    return true;
}

bool on_craft(Hotel& h, Connection& c, Reader& r) {
    const int32_t item_id = r.i32();
    const std::string name(r.str());
    if (!r.ok()) return false;
    with_altar(h, *c.user, item_id, [name](Hotel& h, User& u, const Altar& altar) {
        if (altar.recipes.empty()) return;  // Arcturus's altar is null: nothing
        const auto rec = std::ranges::find(altar.recipes, name, &Recipe::name);
        if (rec == altar.recipes.end()) return send_to(u, CraftingResultComposer{nullptr});
        if (!altar.can_make(*rec)) return send_to(u, AlertLimitedSoldOutComposer{});
        // Each ingredient, so many of the user's items of its furniture.
        std::vector<int32_t> used;
        for (const Ingredient& i : rec->ingredients) {
            int32_t needed = i.amount;
            for (const inventory::Item& item : u.inventory.items.items())
                if (needed > 0 && item.definition_id == i.definition_id) {
                    used.push_back(item.id);
                    needed--;
                }
            if (needed > 0) return;  // as Arcturus: nothing is sent
        }
        if (!make(h, u, *rec, used, false)) send_to(u, CraftingResultComposer{nullptr});
    });
    return true;
}

bool on_crafting_recipes_available(Hotel& h, Connection& c, Reader& r) {
    const int32_t item_id = r.i32();
    std::vector<int32_t> ids;
    if (!read_items(r, ids)) return false;
    std::erase_if(ids, [&c](int32_t id) { return !c.user->inventory.items.find(id); });  // those not the user's are not counted
    Amounts items;
    count_items(*c.user, ids, items);
    with_altar(h, *c.user, item_id, [items](Hotel&, User& u, const Altar& altar) {
        if (altar.recipes.empty()) return;
        if (const Recipe* same = recipe_of(altar, items); same && knows(u, same->id)) return;
        // CraftingAltar.matchRecipes: each recipe, not sold out, that has each furniture given, with no fewer than given; exactly the
        // recipe when it has as many ingredients as there are furniture, each of the same amount. The user's known ones are not
        // counted.
        int32_t count = 0;
        bool found = false;
        for (const Recipe& rec : altar.recipes) {
            if (!altar.can_make(rec)) continue;
            bool fits = true, exact = items.size() == rec.ingredients.size();
            for (const auto& [definition, n] : items) {
                const auto it = std::ranges::find(rec.ingredients, definition, &Ingredient::definition_id);
                if (it == rec.ingredients.end() || it->amount < n) {
                    fits = false;
                    break;
                }
                if (it->amount != n) exact = false;
            }
            if (!fits || knows(u, rec.id)) continue;
            count++;
            found = found || exact;
        }
        send_to(u, CraftingRecipesAvailableComposer{count, found});
    });
    return true;
}

bool on_craft_secret(Hotel& h, Connection& c, Reader& r) {
    const int32_t item_id = r.i32();
    Amounts items;
    std::vector<int32_t> ids;
    if (!read_items(r, ids)) return false;
    Room* room = c.user->room;
    if (!room || !find_item(*room, item_id) || !count_items(*c.user, ids, items)) return send(c, CraftingResultComposer{nullptr}), true;
    with_altar(h, *c.user, item_id, [ids](Hotel& h, User& u, const Altar& altar) {
        // Counted again: while Redis answered, an item could have gone (placed, offered, sold), and made would be the reward
        // with the item kept.
        Amounts items;
        if (!count_items(u, ids, items)) return send_to(u, CraftingResultComposer{nullptr});
        const Recipe* rec = recipe_of(altar, items);
        if (!rec) return send_to(u, CraftingResultComposer{nullptr});
        if (!altar.can_make(*rec)) return send_to(u, AlertLimitedSoldOutComposer{});
        if (!make(h, u, *rec, ids, true)) send_to(u, CraftingResultComposer{nullptr});
    });
    return true;
}

void route_crafting(Router& router) {
    namespace in = packets::in;
    router.add(in::GET_CRAFTABLE_PRODUCTS, on_craftable_products);
    router.add(in::GET_CRAFTING_RECIPE, on_crafting_recipe);
    router.add(in::CRAFT, on_craft);
    router.add(in::GET_CRAFTING_RECIPES_AVAILABLE, on_crafting_recipes_available);
    router.add(in::CRAFT_SECRET, on_craft_secret);
}

}  // namespace hotel
