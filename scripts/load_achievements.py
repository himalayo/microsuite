#!/usr/bin/env python3
"""Loads the achievements table from a MySQL dump into the board's Redis, replacing what was there:

    python3 scripts/load_achievements.py path/to/base_database.sql

Writes the hash achievements: name -> "level:progress_needed,..." with the levels in ascending order, in one MULTI, so the board never
sees half a table. The board sends it all as InventoryAchievements at login. Redis's address and password come from main/secrets.h.
Standard library only."""
import re, sys

import hotel_secrets
from load_clothing import Redis, unescape

INSERT = re.compile(r"INSERT INTO `achievements`(?:\s*\([^)]*\))? VALUES\s*(.*?);\s*$", re.S | re.M)
# (id, 'name', 'category', level, reward_amount, reward_type, points, progress_needed, 'visible')
ROW = re.compile(r"\(\s*\d+\s*,\s*'((?:[^'\\]|\\.)*)'\s*,\s*'[^']*'\s*,\s*(-?\d+)\s*,\s*-?\d+\s*,\s*-?\d+\s*,\s*(?:-?\d+|NULL)\s*,"
                 r"\s*(-?\d+)\s*,\s*'[^']*'\s*\)")


def read_dump(path):
    """{name: {level: progress_needed}} from every INSERT INTO `achievements` in the dump. A repeated level keeps its last row, as
    Arcturus's map of levels does."""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    out = {}
    for values in INSERT.findall(text):
        for name, level, progress in ROW.findall(values):
            out.setdefault(unescape(name), {})[int(level)] = int(progress)
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    achievements = read_dump(sys.argv[1])
    if not achievements:
        sys.exit("no achievements rows in that file")
    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])
    pairs = [(name, ",".join(f"{lv}:{p}" for lv, p in sorted(levels.items()))) for name, levels in achievements.items()]
    commands = [("MULTI",), ("DEL", "achievements")]
    for i in range(0, len(pairs), 100):
        commands.append(("HSET", "achievements", *[x for pair in pairs[i:i + 100] for x in pair]))
    commands.append(("EXEC",))
    if r.pipeline(commands)[-1] is None:
        sys.exit("the transaction was aborted")
    print(f"loaded {len(pairs)} achievements, {sum(len(v) for v in achievements.values())} levels, "
          f"into Redis at {cfg['REDIS_HOST']}:{cfg['REDIS_PORT']}")


if __name__ == "__main__":
    main()
