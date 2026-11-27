#!/usr/bin/env python3
"""Loads the achievements and achievements_talents tables from a MySQL dump into the board's Redis, replacing what was there:

    python3 scripts/load_achievements.py path/to/base_database.sql

Writes the hash achievements: name -> "id|category|level:progress_needed:reward_amount:reward_type:points,..." with the levels in
ascending order, in one MULTI, so the board never sees half a table. The id is the lowest row id for that name (the first row
Arcturus's SELECT returns, which it takes the id from) and the category is lower case, as Arcturus sends it. The board builds InventoryAchievements and AchievementList from it.

With them, a list talents:<type> (citizenship, helper) for each talent track: its levels in ascending order (Arcturus's ORDER BY
level ASC), a line each of tab-separated fields: the level; its achievements, "id:name:level" comma-separated, those with an id no
achievement has left out as Arcturus leaves them; its reward furniture, "definition:item_name:sprite_id", those items_base has; its
perks; its badges. Redis's address and password come from main/secrets.h. Standard library only."""
import re, sys

import hotel_secrets
from load_clothing import Redis, unescape
from load_furniture import read_dump as read_table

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


def read_talents(path, achievements):
    """{type: [line]} from achievements_talents, as the docstring has them."""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    by_id = {entry[0]: name for name, entry in achievements.items()}
    furniture = {r["id"]: r for r in read_table(None, "items_base", text)}
    rows = read_table(None, "achievements_talents", text)
    out = {}
    for row in sorted(rows, key=lambda r: int(r["level"])):
        ids, levels = row["achievement_ids"].split(","), row["achievement_levels"].split(",")
        tasks = []
        if len(ids) == len(levels):  # Arcturus takes none when the two lists differ
            for i, lv in zip(ids, levels):
                if i and lv and int(i) in by_id:
                    tasks.append(f"{i}:{by_id[int(i)]}:{int(lv)}")
        furni = [f"{i}:{furniture[i]['item_name']}:{furniture[i]['sprite_id']}" for i in row["reward_furni"].split(",") if i in furniture]
        fields = [str(int(row["level"])), ",".join(tasks), ",".join(furni), row["reward_perks"], row["reward_badges"]]
        if any("\t" in f or "\n" in f for f in fields):
            sys.exit(f"achievements_talents row {row['id']} holds a tab or newline")
        out.setdefault(row["type"], []).append("\t".join(fields))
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
    talents = read_talents(sys.argv[1], achievements)
    commands = [("MULTI",), ("DEL", "achievements", "talents:citizenship", "talents:helper")]
    for i in range(0, len(pairs), 100):
        commands.append(("HSET", "achievements", *[x for pair in pairs[i:i + 100] for x in pair]))
    for kind, lines in sorted(talents.items()):
        commands.append(("RPUSH", f"talents:{kind}", *lines))
    commands.append(("EXEC",))
    if r.pipeline(commands)[-1] is None:
        sys.exit("the transaction was aborted")
    print(f"loaded {len(pairs)} achievements, {sum(len(e[2]) for e in achievements.values())} levels, "
          f"{sum(map(len, talents.values()))} talent levels "
          f"into Redis at {cfg['REDIS_HOST']}:{cfg['REDIS_PORT']}")


if __name__ == "__main__":
    main()
