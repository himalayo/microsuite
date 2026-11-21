#!/usr/bin/env python3
"""Loads the room models (the room_models table) from a MySQL dump into the board's Redis, replacing what was there:

    python3 scripts/load_room_models.py path/to/base_database.sql

Writes the hash room_models: name -> "door_x|door_y|door_dir|club_only|heightmap", in one MULTI, so the board never sees half a
table. club_only is 0 or 1; the heightmap comes last, as in the database (rows separated by \\r\\n). The board checks new rooms'
models against it, and will read a room's heightmap from it when someone enters. Redis's address and password come from
main/secrets.h. Standard library only."""
import re, sys

import hotel_secrets
from load_clothing import Redis, unescape

INSERT = re.compile(r"INSERT INTO `room_models`(?:\s*\([^)]*\))? VALUES\s*(.*?);\s*$", re.S | re.M)
# ('name', door_x, door_y, door_dir, 'heightmap', 'public_items', 'club_only')
ROW = re.compile(r"\(\s*'((?:[^'\\]|\\.)*)'\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*'((?:[^'\\]|\\.)*)'\s*,"
                 r"\s*'(?:[^'\\]|\\.)*'\s*,\s*'([01])'\s*\)")
KEY = "room_models"


def read_dump(path):
    """{name: value} from every INSERT INTO `room_models` in the dump; a repeated name keeps its last row."""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    out = {}
    for values in INSERT.findall(text):
        for name, x, y, direction, heightmap, club_only in ROW.findall(values):
            out[unescape(name)] = f"{x}|{y}|{direction}|{club_only}|{unescape(heightmap)}"
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    models = read_dump(sys.argv[1])
    if not models:
        sys.exit("no room_models rows in that file")
    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])
    pairs = sorted(models.items())
    commands = [("MULTI",), ("DEL", KEY)]
    for i in range(0, len(pairs), 20):
        commands.append(("HSET", KEY, *[x for pair in pairs[i:i + 20] for x in pair]))
    commands.append(("EXEC",))
    if r.pipeline(commands)[-1] is None:
        sys.exit("the transaction was aborted")
    print(f"loaded {len(models)} room models, {sum(map(len, models.values()))} bytes, into Redis at "
          f"{cfg['REDIS_HOST']}:{cfg['REDIS_PORT']}")


if __name__ == "__main__":
    main()
