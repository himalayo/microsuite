#!/usr/bin/env python3
"""Loads the pet data (pet_actions, pet_commands, pet_commands_data, pet_breeds, pet_vocals, pet_breeding_races) from a MySQL dump
into the board's Redis, replacing what was there:

    python3 scripts/load_pets.py path/to/base_database.sql

Writes, in one MULTI, so the board never sees half of it:
  pet_type:<type>   hash, a pet type's (a pet_actions row's) data:
                      name, offspring        pet_name, offspring_type (-1: none)
                      happy, tired, random   the actions, as the database has them (statuses, split at ";")
                      swim                   can_swim, 0 or 1
                      commands               "id:required_level,..." in pet_commands' order
                      races                  "race:colour one:colour two:has one:has two;..." pet_breeds' rows of the type, by race,
                                             then colours (as Arcturus orders them); has one and has two 0 or 1
                      breeding               "rarity:breed;..." pet_breeding_races' rows of the type
                      vocal:<KIND>           the type's pet_vocals of that kind, one a line, then those of a negative pet_id, which
                                             go to every type (Arcturus's generalPetVocals); pet_id 0's are type 0's alone
  pet_commands      hash, command id -> "text|required_level|reward_xp|cost_happiness|cost_energy"
  pet_types         set, every type loaded
Redis's address and password come from main/secrets.h. Standard library only."""
import re, sys

import hotel_secrets
from load_clothing import Redis, unescape

STR = r"'((?:[^'\\]|\\.)*)'"
NUM = r"(-?\d+)"


def rows(text, table, *columns):
    """The rows of every INSERT INTO `table`, each a tuple of its columns (STR or NUM patterns), in dump order."""
    insert = re.compile(r"INSERT INTO `" + table + r"`(?:\s*\([^)]*\))? VALUES\s*(.*?);\s*$", re.S | re.M)
    row = re.compile(r"\(\s*" + r"\s*,\s*".join(columns) + r"\s*\)")
    out = []
    for values in insert.findall(text):
        for r in row.findall(values):
            out.append(tuple(unescape(x) if isinstance(x, str) else x for x in (r if isinstance(r, tuple) else (r,))))
    return out


def read_dump(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    types = {}
    # (id, pet_type, pet_name, offspring_type, happy_actions, tired_actions, random_actions, can_swim)
    for _id, kind, name, offspring, happy, tired, random, swim in rows(text, "pet_actions", NUM, NUM, STR, NUM, STR, STR, STR,
                                                                     r"'([01])'"):
        types[int(kind)] = {"name": name, "offspring": offspring, "happy": happy, "tired": tired, "random": random,
                            "swim": swim, "commands": [], "races": [], "breeding": [], "vocals": {}}
    commands = {}
    for cid, text_, level, xp, happiness, energy in rows(text, "pet_commands_data", NUM, STR, NUM, NUM, NUM, NUM):
        commands[int(cid)] = (text_, level, xp, happiness, energy)
    for pet, cid in rows(text, "pet_commands", NUM, NUM):
        if int(pet) in types and int(cid) in commands:
            types[int(pet)]["commands"].append(f"{cid}:{commands[int(cid)][1]}")
    for race, one, two, has_one, has_two in sorted(
            rows(text, "pet_breeds", NUM, NUM, NUM, r"'([01])'", r"'([01])'"), key=lambda r: (int(r[0]), int(r[1]), int(r[2]))):
        if int(race) in types:
            types[int(race)]["races"].append(f"{race}:{one}:{two}:{has_one}:{has_two}")
    for kind, rarity, breed in rows(text, "pet_breeding_races", NUM, NUM, NUM):
        if int(kind) in types:
            types[int(kind)]["breeding"].append(f"{rarity}:{breed}")
    general = {}
    for pet, kind, message in rows(text, "pet_vocals", NUM, STR, STR):
        message = message.replace("\n", " ")
        if int(pet) < 0:
            general.setdefault(kind.upper(), []).append(message)
        elif int(pet) in types:
            types[int(pet)]["vocals"].setdefault(kind.upper(), []).append(message)
    for t in types.values():
        for kind, messages in general.items():
            t["vocals"].setdefault(kind, []).extend(messages)
    return types, commands


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    types, commands = read_dump(sys.argv[1])
    if not types:
        sys.exit("no pet_actions rows in that file")
    cfg = hotel_secrets.read()
    r = Redis(cfg["REDIS_HOST"], cfg["REDIS_PORT"], cfg["REDIS_PASSWORD"])
    old = r.pipeline([("SMEMBERS", "pet_types")])[0] or []
    batch = [("MULTI",), ("DEL", "pet_types", "pet_commands")]
    batch += [("DEL", f"pet_type:{t.decode() if isinstance(t, bytes) else t}") for t in old]
    for kind, t in sorted(types.items()):
        key = f"pet_type:{kind}"
        fields = {"name": t["name"], "offspring": t["offspring"], "happy": t["happy"], "tired": t["tired"], "random": t["random"],
                  "swim": t["swim"], "commands": ",".join(t["commands"]), "races": ";".join(t["races"]),
                  "breeding": ";".join(t["breeding"])}
        for vocal, messages in t["vocals"].items():
            fields[f"vocal:{vocal}"] = "\n".join(messages)
        batch.append(("DEL", key))
        batch.append(("HSET", key, *[x for pair in fields.items() for x in pair]))
        batch.append(("SADD", "pet_types", str(kind)))
    for cid, (text_, level, xp, happiness, energy) in sorted(commands.items()):
        batch.append(("HSET", "pet_commands", str(cid), f"{text_}|{level}|{xp}|{happiness}|{energy}"))
    batch.append(("EXEC",))
    if r.pipeline(batch)[-1] is None:
        sys.exit("the transaction was aborted")
    print(f"loaded {len(types)} pet types, {len(commands)} pet commands, "
          f"{sum(len(t['races']) for t in types.values())} races, "
          f"{sum(len(m) for t in types.values() for m in t['vocals'].values())} vocals "
          f"into Redis at {cfg['REDIS_HOST']}:{cfg['REDIS_PORT']}")


if __name__ == "__main__":
    main()
