#!/usr/bin/env python3
"""Loads the achievements table from a MySQL dump into the board's Redis, replacing what was there:

    python3 scripts/load_achievements.py path/to/base_database.sql

Writes the hash achievements: name -> "id|category|level:progress_needed:reward_amount:reward_type:points,..." with the levels in
ascending order, in one MULTI, so the board never sees half a table. The id is the lowest row id for that name (the first row
Arcturus's SELECT returns, which it takes the id from) and the category is lower case, as Arcturus sends it. The board builds InventoryAchievements and AchievementList from it. Redis's
address and password come from main/secrets.h. Standard library only."""
import re, sys

import hotel_secrets
from load_clothing import Redis, unescape

INSERT = re.compile(r"INSERT INTO `achievements`(?:\s*\([^)]*\))? VALUES\s*(.*?);\s*$", re.S | re.M)
# (id, 'name', 'category', level, reward_amount, reward_type, points, progress_needed, 'visible')
ROW = re.compile(r"\(\s*(\d+)\s*,\s*'((?:[^'\\]|\\.)*)'\s*,\s*'([^']*)'\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+|NULL)\s*,"
                 r"\s*(-?\d+)\s*,\s*'[^']*'\s*\)")


def read_dump(path):
    """{name: (id, category, {level: (progress_needed, reward_amount, reward_type, points)})} from every INSERT INTO `achievements`
    in the dump. A repeated level keeps its last row, as Arcturus's map of levels does; points NULL is 0, as JDBC's getInt reads it."""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    out = {}
    for values in INSERT.findall(text):
        for i, name, category, level, amount, rtype, points, progress in ROW.findall(values):
            name = unescape(name)
            old = out.get(name)
            levels = old[2] if old else {}
            levels[int(level)] = (int(progress), int(amount), int(rtype), 0 if points == "NULL" else int(points))
            if not old or int(i) < old[0]:
                out[name] = (int(i), category.lower(), levels)
    return out


def encode(entry):
    i, category, levels = entry
    return f"{i}|{category}|" + ",".join(f"{lv}:{p}:{a}:{t}:{pts}" for lv, (p, a, t, pts) in sorted(levels.items()))


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    achievements = read_dump(sys.argv[1])
    if not achievements:
        sys.exit("no achievements rows in that file")
    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])
    pairs = [(name, encode(entry)) for name, entry in achievements.items()]
    commands = [("MULTI",), ("DEL", "achievements")]
    for i in range(0, len(pairs), 100):
        commands.append(("HSET", "achievements", *[x for pair in pairs[i:i + 100] for x in pair]))
    commands.append(("EXEC",))
    if r.pipeline(commands)[-1] is None:
        sys.exit("the transaction was aborted")
    print(f"loaded {len(pairs)} achievements, {sum(len(e[2]) for e in achievements.values())} levels, "
          f"into Redis at {cfg['REDIS_HOST']}:{cfg['REDIS_PORT']}")


if __name__ == "__main__":
    main()
