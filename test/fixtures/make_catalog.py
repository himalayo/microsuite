#!/usr/bin/env python3
"""Writes test/fixtures/catalog.sql: the INSERTs of the four tables the hotel reads from Redis, from an Arcturus base database dump,
so the end-to-end test (scripts/docker_check.sh e2e) can load Redis without the whole 4 MB dump:

    python3 test/fixtures/make_catalog.py path/to/base_database.sql

The committed fixture is from clusterfuck's default-database/base_database.sql (github.com/himalayo/clusterfuck).

The tables are the ones scripts/load_achievements.py, load_clothing.py, load_navigator.py and load_room_models.py read, and the
statements are copied as they are, in the dump's order, so those scripts read the fixture as they read the dump. test_poc.py's
expectations (achievement counts, the navigator's categories, clothing_squid) are base_database.sql's. Standard library only."""
import pathlib
import re
import sys

TABLES = ("achievements", "catalog_clothing", "navigator_flatcats", "room_models")
OUT = pathlib.Path(__file__).resolve().parent / "catalog.sql"


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    source = pathlib.Path(sys.argv[1])
    text = source.read_text(encoding="utf-8", errors="replace")
    parts = [f"-- {', '.join(TABLES)} from {source.name}, by test/fixtures/make_catalog.py\n"]
    for table in TABLES:
        statements = re.findall(r"^INSERT INTO `%s`.*?;\s*$" % table, text, re.S | re.M)
        if not statements:
            sys.exit(f"no INSERT INTO `{table}` in {source}")
        parts.append(f"\n-- {table}: {len(statements)} statements\n")
        parts.extend(s.rstrip() + "\n" for s in statements)
    OUT.write_text("".join(parts), encoding="utf-8")
    print(f"wrote {OUT.relative_to(pathlib.Path.cwd()) if OUT.is_relative_to(pathlib.Path.cwd()) else OUT}, "
          f"{OUT.stat().st_size} bytes")


if __name__ == "__main__":
    main()
