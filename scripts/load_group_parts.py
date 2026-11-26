#!/usr/bin/env python3
"""Loads the group badge parts (the guilds_elements table) from a MySQL dump into the board's Redis, replacing what was there:

    python3 scripts/load_group_parts.py path/to/base_database.sql

Writes one hash per part type, group_parts:<type> (base, symbol, base_color, symbol_color, background_color): id -> "firstvalue|secondvalue",
in one MULTI, so the board never sees half a table. Every row, enabled or not, as Arcturus's loadGuildParts reads them. Redis's
address and password come from main/secrets.h. Standard library only."""
import re, sys

import hotel_secrets
from load_clothing import Redis, unescape

INSERT = re.compile(r"INSERT INTO `guilds_elements`(?:\s*\([^)]*\))? VALUES\s*(.*?);\s*$", re.S | re.M)
# (id, 'firstvalue', 'secondvalue', 'type', 'enabled')
ROW = re.compile(r"\(\s*(\d+)\s*,\s*'((?:[^'\\]|\\.)*)'\s*,\s*'((?:[^'\\]|\\.)*)'\s*,\s*'((?:[^'\\]|\\.)*)'\s*,\s*'([01])'\s*\)")
TYPES = ("base", "symbol", "base_color", "symbol_color", "background_color")


def read_dump(path):
    """{type: {id: value}} from every INSERT INTO `guilds_elements` in the dump; a repeated (id, type) keeps its last row."""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    out = {t: {} for t in TYPES}
    for values in INSERT.findall(text):
        for part_id, first, second, kind, _enabled in ROW.findall(values):
            if kind in out:
                out[kind][part_id] = f"{unescape(first)}|{unescape(second)}"
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    parts = read_dump(sys.argv[1])
    if not any(parts.values()):
        sys.exit("no guilds_elements rows in that file")
    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])
    commands = [("MULTI",)]
    for kind in TYPES:
        key = f"group_parts:{kind}"
        commands.append(("DEL", key))
        pairs = sorted(parts[kind].items(), key=lambda p: int(p[0]))
        for i in range(0, len(pairs), 50):
            commands.append(("HSET", key, *[x for pair in pairs[i:i + 50] for x in pair]))
    commands.append(("EXEC",))
    if r.pipeline(commands)[-1] is None:
        sys.exit("the transaction was aborted")
    print("loaded group parts: " + ", ".join(f"{len(parts[k])} {k}" for k in TYPES) +
          f", into Redis at {cfg['REDIS_HOST']}:{cfg['REDIS_PORT']}")


if __name__ == "__main__":
    main()
