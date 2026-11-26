#!/usr/bin/env python3
"""Writes test/fixtures/catalog.sql: the INSERTs of the tables the hotel reads from Redis, from an Arcturus base database dump, so the
end-to-end test (scripts/docker_check.sh e2e) can load Redis without the whole 4 MB dump:

    python3 test/fixtures/make_catalog.py path/to/base_database.sql

The committed fixture is from clusterfuck's default-database/base_database.sql (github.com/himalayo/clusterfuck).

The tables are the ones scripts/load_achievements.py, load_catalog.py, load_clothing.py, load_furniture.py, load_group_parts.py,
load_navigator.py and load_room_models.py read, and the statements are copied as they are, in the dump's order, so those scripts read the fixture as they
read the dump. test_poc.py's expectations (achievement counts, the navigator's categories, clothing_squid) are base_database.sql's.
Of items_base, 10,000 rows and most of the dump, only the rows in FURNITURE are copied, with its CREATE TABLE, which names the
columns for load_furniture.py. Of the catalog, only the offers of that furniture alone (catalog_items), and their pages, the front
page and the pages above them (catalog_pages), with their CREATE TABLEs, as are the featured pages and gift wrappers. Standard
library only."""
import pathlib
import re
import sys

# Copied in this order; catalog_pages last, as which of its rows are copied depends on catalog_items'.
TABLES = ("achievements", "catalog_clothing", "items_base", "navigator_flatcats", "room_models", "catalog_items",
          "catalog_featured_pages", "gift_wrappers", "guilds_elements")
FRONT_PAGE = 1
# items_base rows by id: everyday furniture, and the values base_database.sql has that Arcturus reads in its own way.
FURNITURE = {
    1: "post.it, a wall item",
    4: "bot_generic: type r, stack_height 0, sit, lay and walk",
    7: "avatar_effect158: type e, customparams, effects",
    8: "room_ad_plus_badge: type b, multiheight 0",
    20: "table_norja_med", 30: "chair_norja", 41: "bed_polyfon", 59: "carpet_standard", 1627: "rare_dragonlamp*1",
    127: "bar_polyfon: vending_ids",
    129: "bottle: dice",
    202: "door: teleport",
    244: "divider_poly3: gate",
    1001: "Chess: an upper-case name",
    2171: "sound_machine*1: an interaction Arcturus does not know",
    3023: "kinkysofa: allow_sit 2",
    3500: "fball_audbench: multiheight",
    4221: "horse_saddle1: vending_ids empty",
    4987: "easter13_egg_3: interaction_modes_count 20000",
    5502: "xmas13_candycane2: type empty",
    9745: "hween_dragengage: type 2",
    20060: "DEAL_HC_1: type h",
    45470: "diamond_painting2", 45473: "diamond_painting2 again: furni:by_name keeps the lower id",
}
OUT = pathlib.Path(__file__).resolve().parent / "catalog.sql"


def offer_of_furniture(statement):
    """Whether the catalog_items INSERT is an offer of FURNITURE alone."""
    item_ids = re.match(r"INSERT INTO `catalog_items` VALUES \(\d+, '([^']*)',", statement)[1]
    ids = [part.split(":")[0] for part in item_ids.split(";") if part]
    return bool(ids) and all(i.isdigit() and int(i) in FURNITURE for i in ids)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    source = pathlib.Path(sys.argv[1])
    text = source.read_text(encoding="utf-8", errors="replace")
    parts = [f"-- {', '.join(TABLES + ('catalog_pages',))} from {source.name}, by test/fixtures/make_catalog.py\n"]
    pages = set()
    for table in TABLES:
        statements = re.findall(r"^INSERT INTO `%s`.*?;\s*$" % table, text, re.S | re.M)
        if not statements:
            sys.exit(f"no INSERT INTO `{table}` in {source}")
        if table == "items_base":
            statements = [s for s in statements if int(re.match(r"INSERT INTO `items_base` VALUES \((\d+),", s)[1]) in FURNITURE]
            if len(statements) != len(FURNITURE):
                sys.exit(f"items_base: {len(statements)} of the {len(FURNITURE)} rows in FURNITURE are in {source}")
            statements.insert(0, re.search(r"^CREATE TABLE `items_base`.*?;\s*$", text, re.S | re.M)[0])
        if table == "catalog_items":
            statements = [s for s in statements if offer_of_furniture(s)]
            pages = {FRONT_PAGE} | {int(re.match(r"INSERT INTO `catalog_items` VALUES \(\d+, '[^']*', (-?\d+),", s)[1])
                                    for s in statements}
        if table in ("catalog_items", "catalog_featured_pages", "gift_wrappers"):
            statements.insert(0, re.search(r"^CREATE TABLE `%s`.*?;\s*$" % table, text, re.S | re.M)[0])
        if table in ("items_base", "catalog_items", "catalog_featured_pages", "gift_wrappers"):
            parts.append(f"\n-- {table}: CREATE TABLE and {len(statements) - 1} of its rows\n")
        else:
            parts.append(f"\n-- {table}: {len(statements)} statements\n")
        parts.extend(s.rstrip() + "\n" for s in statements)
    statements = re.findall(r"^INSERT INTO `catalog_pages`.*?;\s*$", text, re.S | re.M)
    parent = {int(m[1]): int(m[2]) for m in (re.match(r"INSERT INTO `catalog_pages` VALUES \((\d+), (-?\d+),", s) for s in statements)}
    for p in list(pages):
        while p in parent and parent[p] != -1:
            p = parent[p]
            pages.add(p)
    statements = [s for s in statements if int(re.match(r"INSERT INTO `catalog_pages` VALUES \((\d+),", s)[1]) in pages]
    statements.insert(0, re.search(r"^CREATE TABLE `catalog_pages`.*?;\s*$", text, re.S | re.M)[0])
    parts.append(f"\n-- catalog_pages: CREATE TABLE and {len(statements) - 1} of its rows\n")
    parts.extend(s.rstrip() + "\n" for s in statements)
    OUT.write_text("".join(parts), encoding="utf-8")
    print(f"wrote {OUT.relative_to(pathlib.Path.cwd()) if OUT.is_relative_to(pathlib.Path.cwd()) else OUT}, "
          f"{OUT.stat().st_size} bytes")


if __name__ == "__main__":
    main()
