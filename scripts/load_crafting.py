#!/usr/bin/env python3
"""Loads crafting (crafting_altars_recipes, crafting_recipes and crafting_recipes_ingredients) from a MySQL dump into the board's
Redis, replacing what was there:

    python3 scripts/load_crafting.py path/to/base_database.sql

Arcturus's CraftingManager takes the enabled recipes of each altar, the furniture an altar is (items_base); a recipe's ingredients
are the furniture it needs, so many of each. Here:

    crafting:altar:<definition>   list: the altar's recipes, one a line, by recipe id
    crafting:recipes              hash: recipe name -> its line (CraftingManager.getRecipe(name), any altar's)
    crafting:remaining            hash: recipe id -> how many more a limited recipe makes; set from crafting_recipes.remaining only
                                  where it has no count yet, so the hotel's crafts survive loading again. Never deleted here.

A line is tab-separated: id, product_name, reward definition, reward item_name, secret (0 or 1), limited (0 or 1), achievement,
ingredients ("definition:item_name:amount" comma-separated). An ingredient, reward or altar that items_base does not have is left
out, as Arcturus leaves it (a recipe with no reward, which Arcturus could not show, with it). Everything is written in one MULTI.
Redis's address and password come from main/secrets.h. Standard library only."""
import sys

import hotel_secrets
from load_clothing import Redis
from load_furniture import read_dump


def clean(*fields):
    return not any("\t" in f or "\n" in f or "," in f or ":" in f for f in fields)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(sys.argv[1], encoding="utf-8", errors="replace") as f:
        text = f.read()
    furniture = {int(r["id"]): r for r in read_dump(None, "items_base", text) if r.get("id", "").isdigit()}
    recipes = {int(r["id"]): r for r in read_dump(None, "crafting_recipes", text)}
    ingredients = {}
    for row in read_dump(None, "crafting_recipes_ingredients", text):
        ingredients.setdefault(int(row["recipe_id"]), {})[int(row["item_id"])] = int(row["amount"])  # a repeated item: its last
    skipped, lines, by_name, remaining = [], {}, {}, {}
    for i, r in sorted(recipes.items()):
        if r["enabled"] != "1":
            continue
        reward = furniture.get(int(r["reward"]))
        parts = [f"{d}:{furniture[d]['item_name']}:{n}" for d, n in sorted(ingredients.get(i, {}).items()) if d in furniture]
        if not reward or not parts:
            skipped.append(f"crafting_recipes row {i} (no reward furniture, or no ingredient Arcturus knows)")
            continue
        if not clean(r["product_name"], reward["item_name"], r["achievement"]) or not clean(*(furniture[d]["item_name"] for d in ingredients[i] if d in furniture)):
            skipped.append(f"crafting_recipes row {i} (a tab, newline, comma or colon in a name)")
            continue
        lines[i] = "\t".join([str(i), r["product_name"], r["reward"], reward["item_name"], "1" if r["secret"] == "1" else "0",
                              "1" if r["limited"] == "1" else "0", r["achievement"], ",".join(parts)])
        by_name.setdefault(r["product_name"], lines[i])
        if r["limited"] == "1":
            remaining[i] = r["remaining"]
    altars = {}
    for row in read_dump(None, "crafting_altars_recipes", text):
        altar, recipe = int(row["altar_id"]), int(row["recipe_id"])
        if altar in furniture and recipe in lines:
            altars.setdefault(altar, set()).add(recipe)
    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])
    old = []
    cursor = b"0"
    while True:
        cursor, keys = r.call("SCAN", cursor, "MATCH", "crafting:altar:*", "COUNT", 1000)
        old += keys
        if cursor in (b"0", "0", 0):
            break
    commands = [("MULTI",), ("DEL", "crafting:recipes", *old)]
    for altar, ids in sorted(altars.items()):
        commands.append(("RPUSH", f"crafting:altar:{altar}", *[lines[i] for i in sorted(ids)]))
    if by_name:
        commands.append(("HSET", "crafting:recipes", *[x for pair in sorted(by_name.items()) for x in pair]))
    for i, n in sorted(remaining.items()):
        commands.append(("HSETNX", "crafting:remaining", str(i), n))
    commands.append(("EXEC",))
    if r.pipeline(commands)[-1] is None:
        sys.exit("the transaction was aborted")
    for s in skipped:
        print(f"left out {s}")
    print(f"loaded {len(altars)} crafting altars, {len(lines)} recipes into Redis at {cfg['REDIS_HOST']}:{cfg['REDIS_PORT']}")


if __name__ == "__main__":
    main()
