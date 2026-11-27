#!/usr/bin/env python3
"""Loads the furniture definitions (the items_base table) from a MySQL dump into the board's Redis, replacing what was there:

    python3 scripts/load_furniture.py path/to/base_database.sql

Writes furni:<id> as a hash with a field per column but id, values as the database has them, and furni:by_name as a hash
item_name -> id (the lowest id, where a name is used twice), all in one MULTI, so the board never sees half a table. The hotel
reads them as Arcturus reads its rows (hotel/items/definitions.hpp); a row Arcturus could not load (a number that does not parse,
a short that does not fit) is left out, and named.

Also the soundtracks the jukebox plays (Arcturus's ItemManager loads them too): soundtrack:<id> as a hash code, name, author, track,
length (seconds), and soundtrack:by_code as a hash code -> id (the last row's, as Arcturus's map keeps it). A row whose id or length
is not an int is left out.

Redis's address and password come from main/secrets.h. Standard library only."""
import math, re, sys

import hotel_secrets
from load_clothing import Redis, unescape

TABLE = "items_base"
# The fields the hotel reads (FIELDS in hotel/items/definitions.hpp): every column but id.
FIELDS = ("sprite_id", "public_name", "item_name", "type", "width", "length", "stack_height", "allow_stack", "allow_sit",
          "allow_lay", "allow_walk", "allow_gift", "allow_trade", "allow_recycle", "allow_marketplace_sell",
          "allow_inventory_stack", "interaction_type", "interaction_modes_count", "vending_ids", "multiheight", "customparams",
          "effect_id_male", "effect_id_female", "clothing_on_walk")
INTS = {"sprite_id": 31, "width": 15, "length": 15, "interaction_modes_count": 15, "effect_id_male": 15, "effect_id_female": 15}
FLAGS = [f for f in FIELDS if f.startswith("allow_")]

VALUE = re.compile(r"\s*(?:'((?:[^'\\]|\\.)*)'|(NULL)|([-+0-9.eE]+))\s*")
DECIMAL = re.compile(r"-?\d+")
NUMBER = re.compile(r"[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?")


def rows_of(values):
    """The tuples of one VALUES list, each a list of str (None for NULL)."""
    pos, out = 0, []
    while pos < len(values):
        while pos < len(values) and values[pos] in " \t\r\n,":
            pos += 1
        if pos >= len(values):
            break
        if values[pos] != "(":
            raise ValueError(f"expected a tuple at {values[pos:pos + 40]!r}")
        pos += 1
        row = []
        while True:
            m = VALUE.match(values, pos)
            if not m:
                raise ValueError(f"unreadable value at {values[pos:pos + 40]!r}")
            row.append(unescape(m[1]) if m[1] is not None else None if m[2] else m[3])
            pos = m.end()
            if values[pos] == ",":
                pos += 1
            elif values[pos] == ")":
                pos += 1
                break
            else:
                raise ValueError(f"unexpected {values[pos:pos + 40]!r}")
        out.append(row)
    return out


def read_dump(path, table=TABLE, text=None):
    """[{column: value}] for every row of the table in the dump, by the CREATE TABLE's column order or the INSERT's own. text: the
    dump, already read."""
    if text is None:
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read()
    create = re.search(r"CREATE TABLE `%s`\s*\((.*?)\n\)" % table, text, re.S)
    table_columns = re.findall(r"^\s*`([^`]+)`", create[1], re.M) if create else None
    rows = []
    for columns, values in re.findall(r"^INSERT INTO `%s`\s*(?:\(([^)]*)\)\s*)?VALUES\s*(.*?);\s*$" % table, text, re.S | re.M):
        names = re.findall(r"`([^`]+)`", columns) if columns else table_columns
        if not names:
            sys.exit(f"no CREATE TABLE `{table}` to name the columns by")
        for row in rows_of(values):
            if len(row) != len(names):
                sys.exit(f"a row of {len(row)} values for {len(names)} columns")
            rows.append(dict(zip(names, row)))
    return rows


def java_split(s, sep):
    parts = s.split(sep)
    while parts and parts[-1] == "":
        parts.pop()
    return parts


def problem(row):
    """Why Arcturus could not load the row (and the hotel would not read it), or None. As ItemDefinition::parse."""
    for f in FIELDS:
        if row.get(f) is None:
            return f"no {f}"
    for f, bits in INTS.items():
        if not DECIMAL.fullmatch(row[f]) or not -(1 << bits) <= int(row[f]) < 1 << bits:
            return f"{f} {row[f]!r}"
    for f in FLAGS:
        if not DECIMAL.fullmatch(row[f]) or not -(1 << 31) <= int(row[f]) < 1 << 31:
            return f"{f} {row[f]!r}"
    if not NUMBER.fullmatch(row["stack_height"]) or not math.isfinite(float(row["stack_height"])):
        return f"stack_height {row['stack_height']!r}"
    for part in java_split(row["vending_ids"].replace(";", ","), ","):
        d = part.replace(" ", "")
        d = d[1:] if len(d) > 1 and d[0] == "+" else d
        if not DECIMAL.fullmatch(d) or not -(1 << 31) <= int(d) < 1 << 31:
            return f"vending_ids {row['vending_ids']!r}"
    if ";" in row["multiheight"]:
        for part in java_split(row["multiheight"], ";"):
            p = part.strip("".join(map(chr, range(33))))
            if not NUMBER.fullmatch(p) or not math.isfinite(float(p)):
                return f"multiheight {row['multiheight']!r}"
    return None


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    rows = read_dump(sys.argv[1])
    if not rows:
        sys.exit(f"no {TABLE} rows in that file")
    good, skipped = {}, []
    for row in rows:
        why = problem(row) if DECIMAL.fullmatch(row.get("id") or "") else "no id"
        if why:
            skipped.append(f"{row.get('id')} ({why})")
        else:
            good[int(row["id"])] = row  # a repeated id keeps its last row
    by_name = {}
    for i in sorted(good, reverse=True):
        by_name[good[i]["item_name"]] = i
    tracks, by_code = {}, {}
    for row in read_dump(sys.argv[1], "soundtracks"):
        if DECIMAL.fullmatch(row.get("id") or "") and DECIMAL.fullmatch(row.get("length") or ""):
            tracks[int(row["id"])] = row
            by_code[row["code"]] = row["id"]

    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])
    old, cursor = [], "0"
    while True:
        cursor, keys = r.call("SCAN", cursor, "MATCH", "furni:*", "COUNT", 1000)
        old += keys
        cursor = cursor.decode()
        if cursor == "0":
            break
    while True:
        cursor, keys = r.call("SCAN", cursor, "MATCH", "soundtrack:*", "COUNT", 1000)
        old += keys
        cursor = cursor.decode()
        if cursor == "0":
            break

    commands = [("MULTI",)]
    commands += [("DEL", k) for k in old]
    for i, row in sorted(good.items()):
        commands.append(("HSET", f"furni:{i}", *[x for f in FIELDS for x in (f, row[f])]))
    names = sorted(by_name.items())
    for k in range(0, len(names), 500):
        commands.append(("HSET", "furni:by_name", *[x for pair in names[k:k + 500] for x in pair]))
    for i, row in sorted(tracks.items()):
        commands.append(("HSET", f"soundtrack:{i}", *[x for f in ("code", "name", "author", "track", "length") for x in (f, row[f] or "")]))
    if by_code:
        commands.append(("HSET", "soundtrack:by_code", *[x for pair in sorted(by_code.items()) for x in pair]))
    commands.append(("EXEC",))
    if r.pipeline(commands)[-1] is None:
        sys.exit("the transaction was aborted")
    for s in skipped:
        print(f"left out {TABLE} row {s}: Arcturus could not load it")
    print(f"loaded {len(good)} furniture definitions and {len(tracks)} soundtracks into Redis at {cfg['REDIS_HOST']}:{cfg['REDIS_PORT']} "
          f"(replaced {len(old)} keys)")


if __name__ == "__main__":
    main()
