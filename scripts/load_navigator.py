#!/usr/bin/env python3
"""Loads the navigator's room categories (the navigator_flatcats table) from a MySQL dump into the board's Redis, replacing what was
there:

    python3 scripts/load_navigator.py path/to/base_database.sql

Writes the hash navigator:flatcats: id -> "min_rank|max_user_count|can_trade|public|list_type|order_num|caption_save|caption", in one
MULTI, so the board never sees half a table. can_trade and public are 0 or 1; the caption comes last, so it may hold any character.
The board sends them as RoomCategories, and will check new rooms against them. Redis's address and password come from
main/secrets.h. Standard library only."""
import re, sys

import hotel_secrets
from load_clothing import Redis, unescape

INSERT = re.compile(r"INSERT INTO `navigator_flatcats`(?:\s*\([^)]*\))? VALUES\s*(.*?);\s*$", re.S | re.M)
# (id, min_rank, 'caption_save', 'caption', 'can_trade', max_user_count, 'public', list_type, order_num)
ROW = re.compile(r"\(\s*(\d+)\s*,\s*(-?\d+)\s*,\s*'((?:[^'\\]|\\.)*)'\s*,\s*'((?:[^'\\]|\\.)*)'\s*,\s*'([01])'\s*,\s*(-?\d+)\s*,"
                 r"\s*'([01])'\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*\)")
KEY = "navigator:flatcats"


def read_dump(path):
    """{id: value} from every INSERT INTO `navigator_flatcats` in the dump; a repeated id keeps its last row."""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    out = {}
    for values in INSERT.findall(text):
        for i, min_rank, caption_save, caption, can_trade, max_users, public, list_type, order in ROW.findall(values):
            out[int(i)] = f"{min_rank}|{max_users}|{can_trade}|{public}|{list_type}|{order}|{unescape(caption_save)}|{unescape(caption)}"
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    categories = read_dump(sys.argv[1])
    if not categories:
        sys.exit("no navigator_flatcats rows in that file")
    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])
    fields = [x for i, value in sorted(categories.items()) for x in (str(i), value)]
    if r.pipeline([("MULTI",), ("DEL", KEY), ("HSET", KEY, *fields), ("EXEC",)])[-1] is None:
        sys.exit("the transaction was aborted")
    print(f"loaded {len(categories)} room categories into Redis at {cfg['REDIS_HOST']}:{cfg['REDIS_PORT']}")


if __name__ == "__main__":
    main()
