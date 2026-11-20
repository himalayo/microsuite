#!/usr/bin/env python3
"""Loads catalog_clothing from a MySQL dump into the board's Redis, replacing what was there:

    python3 scripts/load_clothing.py path/to/base_database.sql

Writes clothing:<id> as a hash {name, setid} and clothing:by_name as a hash name -> id, all in one MULTI, so the board never sees
half a catalogue. Redis's address and password come from main/secrets.h. Standard library only."""
import re, socket, sys

import hotel_secrets

ROW = re.compile(r"\(\s*(\d+)\s*,\s*'((?:[^'\\]|\\.)*)'\s*,\s*'((?:[^'\\]|\\.)*)'\s*\)")
INSERT = re.compile(r"INSERT INTO `catalog_clothing`(?:\s*\([^)]*\))? VALUES\s*(.*?);\s*$", re.S | re.M)


def unescape(s):
    return re.sub(r"\\(.)", lambda m: {"n": "\n", "r": "\r", "t": "\t", "0": "\0"}.get(m[1], m[1]), s)


def read_dump(path):
    """[(id, name, setid)] from every INSERT INTO `catalog_clothing` in the dump"""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    rows = []
    for values in INSERT.findall(text):
        rows += [(int(i), unescape(n), unescape(s)) for i, n, s in ROW.findall(values)]
    return rows


def encode(*args):
    out = [b"*%d\r\n" % len(args)]
    for a in args:
        a = a if isinstance(a, bytes) else str(a).encode()
        out.append(b"$%d\r\n%s\r\n" % (len(a), a))
    return b"".join(out)


class Redis:
    def __init__(self, host, port, password):
        self.s = socket.create_connection((host, port), timeout=10)
        self.f = self.s.makefile("rb")
        if password and self.call("AUTH", password) != "OK":
            sys.exit("Redis refused the password")

    def reply(self):
        line = self.f.readline().rstrip(b"\r\n")
        kind, rest = line[:1], line[1:]
        if kind == b"+":
            return rest.decode()
        if kind == b"-":
            raise RuntimeError(rest.decode())
        if kind == b":":
            return int(rest)
        if kind == b"$":
            n = int(rest)
            return None if n < 0 else self.f.read(n + 2)[:-2]
        if kind == b"*":
            n = int(rest)
            return None if n < 0 else [self.reply() for _ in range(n)]
        raise RuntimeError(f"unexpected reply {line!r}")

    def call(self, *args):
        self.s.sendall(encode(*args))
        return self.reply()

    def pipeline(self, commands):
        self.s.sendall(b"".join(encode(*c) for c in commands))
        return [self.reply() for _ in commands]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    rows = read_dump(sys.argv[1])
    if not rows:
        sys.exit("no catalog_clothing rows in that file")
    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])

    old, cursor = [], "0"
    while True:
        cursor, keys = r.call("SCAN", cursor, "MATCH", "clothing:*", "COUNT", 1000)
        old += keys
        cursor = cursor.decode()
        if cursor == "0":
            break

    commands = [("MULTI",)]
    commands += [("DEL", k) for k in old]
    for i, name, setid in rows:
        commands.append(("HSET", f"clothing:{i}", "name", name, "setid", setid))
    for i in range(0, len(rows), 500):
        commands.append(("HSET", "clothing:by_name", *[x for row in rows[i:i + 500] for x in (row[1], row[0])]))
    commands.append(("EXEC",))
    results = r.pipeline(commands)
    if results[-1] is None:
        sys.exit("the transaction was aborted")
    print(f"loaded {len(rows)} clothing definitions into Redis at {cfg['REDIS_HOST']}:{cfg['REDIS_PORT']} "
          f"(replaced {len(old)} keys)")


if __name__ == "__main__":
    main()
