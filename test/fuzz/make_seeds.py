#!/usr/bin/env python3
"""Writes the fuzz targets' seed inputs to test/fuzz/seeds/TARGET/: sessions a real client could have, in each target's input format
(described at the top of its .cpp), so the fuzzer starts from logins, room entries, walks and chat rather than from nothing.
Header ids are read from hotel/protocol/packets.hpp. Run it again after changing a format; scripts/host_test.sh replays the seeds."""
import json
import pathlib
import re
import struct

ROOT = pathlib.Path(__file__).resolve().parents[2]
OUT = ROOT / "test" / "fuzz" / "seeds"

src = (ROOT / "components/hotel_core/hotel/protocol/packets.hpp").read_text()
block = src[src.index("namespace in"):]
block = block[:block.index("}")]
IN = {name: int(v) for name, v in re.findall(r"constexpr uint16_t (\w+) = (\d+);", block)}


def s(text):  # a protocol string: int16 length, then the bytes
    b = text.encode()
    return struct.pack(">H", len(b)) + b


def i32(*vs):
    return b"".join(struct.pack(">i", v) for v in vs)


# ---- the world hotel_fuzz starts in: a saved hotel (test/fuzz/world.inc), loaded as a real one loads, and the catalog data its
# modules read. Ids as a fresh hotel's where the seeds below count on them: Alice 1, Bob 2, Alice's room 1, the next room 2.
T = 1767225600  # a time, in Unix seconds: the fake wall clock's day (test/host/fake_platform.hpp)
KINDS = (ROOT / "components/hotel_core/hotel/pets/kinds.hpp").read_text()
HORSE, PLANT, GNOME = (int(re.search(rf"\b{n}_TYPE = (\d+)[,;]", KINDS).group(1)) for n in ("HORSE", "MONSTER_PLANT", "GNOME"))
WORLD_MODEL = ("model_world", "0|5|2|0|" + "\r\n".join(
    "".join("x" if (x, y) in ((3, 3), (4, 3)) else "1" if x >= 8 and y >= 8 else "0" for x in range(12)) for y in range(12)))

# Furniture of each kind the hotel tells apart (hotel/items/interaction.cpp, hotel/wired/): (item_name, interaction, where, changes
# to fake_redis.hpp's furni_row). where is "floor", "wall" or "inventory"; each is Alice's, and she has one of each besides.
FURNITURE = [
    ("chair", "default", "floor", {"allow_sit": "1", "stack_height": "0.50"}),
    ("bed", "default", "floor", {"allow_lay": "1", "width": "1", "length": "2"}),
    ("rug", "default", "floor", {"allow_walk": "1", "stack_height": "0.00"}),
    ("dice", "dice", "floor", {"interaction_modes_count": "7"}),
    ("wheel", "colorwheel", "floor", {"interaction_modes_count": "10"}),
    ("helper", "stack_helper", "floor", {}),
    ("magic", "tile_walkmagic", "floor", {"allow_walk": "1"}),
    ("lift", "multiheight", "floor", {"multiheight": "1.0;0.5;0.0"}),
    ("toner", "background_toner", "floor", {}),
    ("dummy", "mannequin", "floor", {}),
    ("fgate", "football_gate", "floor", {}),
    ("adsbg", "ads_bg", "floor", {}),
    ("lock", "love_lock", "floor", {}),
    ("outfit", "clothing", "inventory", {"customparams": "1"}),
    ("space", "rentable_space", "floor", {"width": "2", "length": "2"}),
    ("present", "gift", "floor", {}),
    ("CF_10", "default", "floor", {}),
    ("jukebox", "jukebox", "floor", {}),
    ("disc", "musicdisc", "inventory", {"type": "s"}),
    ("fridge", "vendingmachine", "floor", {"vending_ids": "4,19"}),
    ("tap", "vendingmachine_no_sides", "floor", {"vending_ids": "2"}),
    ("tv", "youtube", "floor", {}),
    ("gate", "gate", "floor", {}),
    ("cannon", "cannon", "floor", {}),
    ("monster", "crackable_monster", "floor", {}),
    ("score", "wf_highscore", "floor", {}),
    ("door", "teleport", "floor", {}),
    ("pad", "teleporttile", "floor", {"allow_walk": "1"}),
    ("lamp", "switch", "floor", {"interaction_modes_count": "3"}),
    ("remote", "switch_remote_control", "floor", {"interaction_modes_count": "2"}),
    ("terminal", "information_terminal", "floor", {}),
    ("puzzle", "puzzle_box", "floor", {}),
    ("pyramid", "pyramid", "floor", {}),
    ("fxtile", "effect_tile", "floor", {"allow_walk": "1", "effect_id_male": "4", "effect_id_female": "5"}),
    ("trophy", "trophy", "floor", {}),
    ("egg", "crackable", "floor", {}),
    ("badges", "badge_display", "floor", {}),
    ("nest", "breeding_nest", "floor", {}),
    ("roller", "roller", "floor", {"allow_walk": "1", "stack_height": "0.50"}),
    ("oneway", "onewaygate", "floor", {}),
    ("pool", "water_item", "floor", {"allow_walk": "1"}),
    ("timer", "game_timer", "floor", {}),
    ("votes", "vote_counter", "floor", {}),
    ("gflag", "guild_furni", "floor", {}),
    ("ggate", "guild_gate", "floor", {}),
    ("gforum", "guild_forum", "floor", {}),
    ("pole", "sticky_pole", "floor", {}),
    ("bbtile", "battlebanzai_tile", "floor", {"allow_walk": "1"}),
    ("fztile", "freeze_tile", "floor", {"allow_walk": "1"}),
    ("goal", "football_goal_red", "floor", {}),
    ("note", "postit", "wall", {"type": "i"}),
    ("dimmer", "dimmer", "wall", {"type": "i"}),
    ("image", "external_image", "wall", {"type": "i"}),
    ("poster", "default", "wall", {"type": "i"}),
]
# Wired, stacked on one tile: what each box is set to (wired.cpp's record: ints, text, the items it picks by their names here).
WIRED = [
    ("wf_trg_says_something", [0], "hello", []),
    ("wf_trg_walks_on_furni", [], "", ["rug"]),
    ("wf_trg_enter_room", [], "", []),
    ("wf_trg_periodically", [2], "", []),
    ("wf_trg_state_changed", [], "", ["lamp"]),
    ("wf_cnd_user_count_in", [1, 10], "", []),
    ("wf_cnd_has_furni_on", [0], "", ["chair"]),
    ("wf_act_show_message", [], "wired says hi", []),
    ("wf_act_toggle_state", [], "", ["lamp", "wheel"]),
    ("wf_act_move_rotate", [1, 1], "", ["dice"]),
    ("wf_act_teleport_to", [], "", ["pad"]),
    ("wf_act_give_effect", [4], "", []),
    ("wf_act_bot_talk", [0], "Frank\thello", []),
    ("wf_xtra_random", [], "", []),
]
DEFINITION = {}  # item_name -> definition id
WORLD_FURNI = []  # (definition id, item_name, changes)
for i, (name, interaction, where, changes) in enumerate(FURNITURE + [(w, w, "wired", {}) for w, *_ in WIRED]):
    DEFINITION[name] = 100 + i
    WORLD_FURNI.append((100 + i, name, dict({"interaction_type": interaction}, **changes)))
# An altar (a definition of its own) and one recipe: two chairs and a rug make a lamp.
DEFINITION["altar"] = 100 + len(WORLD_FURNI)
WORLD_FURNI.append((DEFINITION["altar"], "altar", {"interaction_type": "default"}))
FURNITURE.append(("altar", "default", "floor", {}))

# Placed in Alice's room: what the seeds below use, and the wired. The board holds HOTEL_MAX_ROOM_ITEMS a room and loads no more
# (the rest of a saved room is dropped), so the others start in her inventory, and some room is left for placing them.
MAX_ROOM_ITEMS = int(re.search(r"#define HOTEL_MAX_ROOM_ITEMS (\d+)", (ROOT / "components/hotel_core/core/config.hpp").read_text()).group(1))
IN_THE_ROOM = {"chair", "bed", "rug", "dice", "wheel", "helper", "lift", "toner", "dummy", "space", "jukebox", "fridge", "tap", "tv", "present", "CF_10",
               "gate", "pad", "lamp", "egg", "trophy", "roller", "gflag", "fxtile", "altar", "note", "dimmer", "image"}
floor_items, wall_items, inventory_items, wired_boxes = [], [], [], []
ITEM = {}  # item_name -> the placed (or, for inventory furniture, the kept) item's id
tiles = [(x, y) for y in range(12) for x in range(12) if (x, y) not in ((0, 5), (3, 3), (4, 3)) and not (x >= 8 and y >= 8)]
for n, (name, interaction, where, changes) in enumerate(FURNITURE):
    item_id = 1000 + n
    ITEM[name] = item_id
    extradata = {"trophy": "Alice\t1-1-2026\tgg", "badges": "ACH_Test1\tAlice\t1-1-2026", "dummy": "M;hd-180-1;Dummy",
                 "note": "FFFF33 hello", "dimmer": "2,1,2,#000000,255", "lamp": "1",
                 # a gift from Bob holding a chair, as hotel/items/interactions/gift.cpp writes one
                 "present": json.dumps({"color": 1, "ribbon": 2, "show_sender": True, "message": "for you", "sender": 2,
                                        "look": "hd-180-1", "items": [{"id": 1900, "definition": 100, "extradata": "0"}]},
                                       separators=(",", ":"))}.get(name, "0")
    if where != "inventory" and name not in IN_THE_ROOM:
        where = "inventory"
    if where == "floor":
        x, y = tiles[n]
        floor_items.append({"id": item_id, "owner": 1, "definition": DEFINITION[name], "x": x, "y": y, "z": 0, "rotation": 2,
                            "extradata": extradata})
    elif where == "wall":
        wall_items.append({"id": item_id, "owner": 1, "definition": DEFINITION[name], "wall": f":w=0,{2 + n % 8} l=10,30 r",
                           "extradata": extradata})
    else:
        inventory_items.append({"id": item_id, "definition": DEFINITION[name], "extradata": extradata})
WIRED_TILE = (9, 1)
for n, (name, ints, text, picks) in enumerate(WIRED):
    item_id = 1500 + n
    floor_items.append({"id": item_id, "owner": 1, "definition": DEFINITION[name], "x": WIRED_TILE[0], "y": WIRED_TILE[1],
                        "z": float(n), "rotation": 0, "extradata": "0"})
    wired_boxes.append({"id": item_id, "ints": ints, "text": text, "items": [ITEM[p] for p in picks]})
assert len(floor_items) + len(wall_items) + 6 <= MAX_ROOM_ITEMS, "the world's room holds more than the board loads"
for n, (_, definition, _) in enumerate(WORLD_FURNI):  # and one of each in Alice's inventory, to place, trade, sell or recycle
    inventory_items.append({"id": 3000 + n, "definition": definition, "extradata": "0"})
inventory_items.append({"id": 3900, "definition": DEFINITION["chair"], "extradata": "0"})  # a second: the recipe takes two

account = {"salt": "00" * 16, "hash": "11" * 32, "iterations": 1024}
world_user = {"look": "hd-180-1.ch-210-66", "motto": "", "gender": "F", "home_room": 0, "credits": 5000, "pixels": 500,
              "points": 50, "respect_received": 0, "respect_given": 0, "respect_to_give": 3, "pet_respect_to_give": 3,
              "allow_name_change": False, "rank": 1, "achievement_score": 0, "achievements": [], "currencies": [[0, 500], [5, 50]]}
alice = dict(world_user, username="Alice", badges=[{"id": 1, "code": "ACH_Test1", "slot": 1}], items=inventory_items)
bob = dict(world_user, username="Bob", gender="M", badges=[{"id": 2, "code": "ACH_Test1", "slot": 0}],
           items=[{"id": 4000, "definition": DEFINITION["chair"], "extradata": "0"},
                  {"id": 4001, "definition": DEFINITION["lamp"], "extradata": "0"}])
carol = dict(world_user, username="Carol", rank=7, badges=[{"id": 3, "code": "ADM", "slot": 1}], items=[])
world_room = {"owner_id": 1, "owner_name": "Alice", "name": "World", "description": "all of it", "model": WORLD_MODEL[0],
              "state": 0, "password": "", "users_max": 25, "category": 1, "trade_mode": 2, "score": 0, "tags": ["fuzz"],
              "paper_floor": "0.0", "paper_wall": "0.0", "paper_landscape": "0.0", "moodlight": "", "wall_thickness": 0,
              "floor_thickness": 0, "wall_height": -1, "hide_wall": False, "allow_pets": True, "allow_pets_eat": True,
              "allow_walkthrough": True, "staff_pick": False, "word_filter": ["bad"], "mute_option": 1, "kick_option": 1,
              "ban_option": 1, "chat_mode": 0, "chat_weight": 1, "chat_speed": 1, "chat_distance": 50, "chat_protection": 2,
              "rights": [], "bans": [], "items": floor_items + wall_items, "wired": wired_boxes}
group = {"owner": 1, "room": 1, "name": "Fuzzers", "description": "a group", "badge": "b0503Xs09114", "state": 0, "rights": True,
         "colour_one": 3, "colour_two": 4, "created": T, "forum": True, "read_forum": 0, "post_messages": 0, "post_threads": 1,
         "mod_forum": 2, "members": [{"user": 1, "rank": 0, "since": T}, {"user": 3, "rank": 2, "since": T + 5}]}
ticket = {"state": 1, "type": 1, "category": 4, "created": T, "sender": 2, "sender_name": "Bob", "reported": 1,
          "reported_name": "Alice", "room": 1, "group": 0, "thread": 0, "post": 0, "mod": 0, "mod_name": "", "message": "help",
          "chat": [{"user": 1, "username": "Alice", "message": "hi"}]}
thread = {"group": 1, "opener": 1, "subject": "First", "created": T, "updated": T + 9, "state": 0, "pinned": True, "locked": False,
          "admin": 0}
post = {"thread": 1, "index": 0, "user": 1, "message": "hello", "created": T, "state": 0, "admin": 0}
reply_post = dict(post, index=1, user=3, message="hi back", created=T + 9, state=20, admin=3, admin_at=T + 20)
views = {"views": [[1, T + 10], [3, T + 11]]}
pet = {"owner": 1, "room": 1, "name": "Rex", "type": 0, "race": 3, "color": "FFFFFF", "experience": 40, "energy": 90,
       "happiness": 80, "respect": 2, "hunger": 10, "thirst": 10, "created": T, "x": 5, "y": 6, "z": 0, "rotation": 2}
horse = dict(pet, name="Bolt", type=HORSE, x=6, y=6, hair_style=2, hair_color=5, saddle=True, anyone_can_ride=True,
             saddle_definition=DEFINITION["rug"])
plant = dict(pet, name="Fern", type=PLANT, x=7, y=6, body=1, hue=2, nose=3, nose_color=4, eyes=5, eyes_color=6, mouth=7,
             mouth_color=8, death=T + 86400, can_breed=True, publicly_breedable=True, died=False)
gnome = dict(pet, name="Gnorm", type=GNOME, room=0, gnome="hd-1")
puppy = dict(pet, name="Pup", room=0)
bartender = {"owner": 1, "room": 1, "name": "Frank", "motto": "beep", "figure": "hd-180-1", "gender": "M", "x": 5, "y": 8, "z": 0,
             "rotation": 4, "chat_auto": True, "chat_random": False, "chat_delay": 10, "dance": 0, "walks": True,
             "type": "bartender", "effect": 0, "bubble": 0}
bot_kept = dict(bartender, name="Robo", room=0, type="generic", chat_auto=False)
offer = {"seller": 2, "price": 10, "state": 1, "listed": T, "sold": 0, "item": 4002, "definition": DEFINITION["chair"],
         "extradata": "", "limited_number": 0, "limited_stack": 0}


def items(*xs):
    return "\n".join(str(x) for x in xs).encode()


# In the saver's order (hotel/persist/persist.cpp): accounts, counters, friendships, friend requests, then each kind it keeps.
SAVED_WORLD = b"\x00".join([
    items("Alice", json.dumps(account), "Carol", json.dumps(account)),
    items("next_user", 4, "next_room", 2, "next_group", 2, "next_ticket", 2, "next_forum_thread", 2, "next_forum_post", 3,
          "next_pet", 6, "next_bot", 3, "next_market_offer", 2),
    items("1:3", "1:0"),
    items("3:2", 5),
    items(1, json.dumps(alice), 2, json.dumps(bob), 3, json.dumps(carol)),
    items(1, json.dumps(world_room)),
    items(1, json.dumps(group)),
    items(1, json.dumps(ticket)),
    items(1, json.dumps(thread)),
    items(1, json.dumps(post), 2, json.dumps(reply_post)),
    items(1, json.dumps(views)),
    items(1, json.dumps(pet), 2, json.dumps(horse), 3, json.dumps(plant), 4, json.dumps(gnome), 5, json.dumps(puppy)),
    items(1, json.dumps(bartender), 2, json.dumps(bot_kept)),
    items(1, json.dumps(offer)),
])

# The catalog's data the modules read, as scripts/load_*.py write it: (kind, key, field, value), kind "hash" or "list" (field
# unused: each is one more line).
recipe = "\t".join(["1", "lamp_recipe", str(DEFINITION["lamp"]), "lamp", "0", "0", "",
                    f"{DEFINITION['chair']}:chair:2,{DEFINITION['rug']}:rug:1"])
WORLD_REDIS = [
    ("hash", "room_models", WORLD_MODEL[0], WORLD_MODEL[1]),
    ("list", f"crafting:altar:{DEFINITION['altar']}", "", recipe),
    ("hash", "crafting:recipes", "lamp_recipe", recipe),
    ("hash", "pet_type:0", "name", "dog"), ("hash", "pet_type:0", "offspring", "-1"),
    ("hash", "pet_type:0", "happy", "sml;dan"), ("hash", "pet_type:0", "tired", "lay"), ("hash", "pet_type:0", "random", "snf"),
    ("hash", "pet_type:0", "swim", "1"), ("hash", "pet_type:0", "commands", "0:1,1:1,2:2,3:2,6:3,7:3,13:4"),
    ("hash", "pet_type:0", "races", "0:1:2:1:1;3:4:5:1:0"), ("hash", "pet_type:0", "breeding", "1:3;2:4"),
    ("hash", "pet_type:0", "vocal:GENERIC_HAPPY", "Woof!"),
    ("hash", f"pet_type:{HORSE}", "name", "horse"), ("hash", f"pet_type:{HORSE}", "races", "0:1:2:1:1"),
    ("hash", f"pet_type:{HORSE}", "commands", "0:1,1:1,2:2"),
    ("hash", f"pet_type:{PLANT}", "name", "monsterplant"), ("hash", f"pet_type:{PLANT}", "races", "0:1:2:0:0"),
    ("hash", "pet_commands", "0", "free|1|5|0|0"), ("hash", "pet_commands", "1", "sit|1|5|1|1"),
    ("hash", "pet_commands", "2", "down|2|10|1|1"), ("hash", "pet_commands", "3", "here|2|10|1|1"),
    ("hash", "soundtrack:1", "code", "track_one"), ("hash", "soundtrack:1", "name", "One"),
    ("hash", "soundtrack:1", "author", "Fuzz"), ("hash", "soundtrack:1", "track", "1:1:4"), ("hash", "soundtrack:1", "length", "30"),
    ("hash", "soundtrack:by_code", "track_one", "1"),
    ("hash", "group_parts:base", "1", "base_basic_1.gif|"), ("hash", "group_parts:symbol", "1", "symbol_star.gif|"),
    ("hash", "group_parts:base_color", "1", "ffd601|"), ("hash", "group_parts:symbol_color", "1", "ffd601|"),
    ("hash", "group_parts:background_color", "1", "ffd601|"),
    ("list", "talents:citizenship", "", "1\t1:RoomEntry:1,2:FriendListSize:1\t\t\tACH_Citizen"),
    ("list", "talents:helper", "", "1\t1:RoomEntry:2\t" + str(DEFINITION["chair"]) + "\tUSE_GUIDE_TOOL\t"),
    ("list", "hotel_view:news", "", "\x1f".join(["1", "News", "text", "Go", "1", "navigator/goto/1", "news.png"])),
    ("list", "catalog:recycler", "", f"1\t{DEFINITION['lamp']}\tlamp\ts\t10"),
    ("hash", "settings", "recycler.value", "2"), ("hash", "settings", "hotel.ecotron.rarity.chance.1", "1"),
    ("hash", "settings", "hotel.marketplace.enabled", "1"), ("hash", "settings", "hotel.trading.enabled", "1"),
    ("hash", "texts", "camera.disabled", "no camera"), ("hash", "texts", "floorplan.permission", "no"),
    ("hash", "furni:by_name", "chair", str(DEFINITION["chair"])), ("hash", "furni:by_name", "lamp", str(DEFINITION["lamp"])),
]


def cxx(b):  # a C++ string literal of any bytes, cut every 100 bytes so the lines stay short
    out, line = [], ""
    for byte in b:
        c = chr(byte)
        line += c if 0x20 <= byte < 0x7f and c not in '"\\?' else f"\\{byte:03o}"
        if len(line) >= 100:
            out.append(f'"{line}"')
            line = ""
    out.append(f'"{line}"')
    return "\n    ".join(out)


def write_world():
    furni = "\n".join("    {%d, %s, {%s}}," % (d, cxx(n.encode()), ", ".join("{%s, %s}" % (cxx(k.encode()), cxx(v.encode()))
                                                                                       for k, v in ch.items()))
                      for d, n, ch in WORLD_FURNI)
    redis = "\n".join("    {%s, %s, %s, %s}," % tuple(cxx(x.encode()) for x in e) for e in WORLD_REDIS)
    (ROOT / "test/fuzz/world.inc").write_text(
        "// Written by test/fuzz/make_seeds.py: run it again rather than editing this. Included by test/fuzz/world.hpp alone.\n\n"
        "// The saved hotel: its replies to the load, cut at \\0, and each at \\n into its items.\n"
        f"inline constexpr std::string_view SAVED{{\n    {cxx(SAVED_WORLD)},\n    {len(SAVED_WORLD)}}};\n\n"
        "// The furniture definitions the world's items have (id, item_name, changes to fake_redis.hpp's furni_row).\n"
        f"inline const Furni FURNITURE[] = {{\n{furni}\n}};\n\n"
        "// The catalog data its modules read (kind, key, field, value).\n"
        f"inline const Entry REDIS[] = {{\n{redis}\n}};\n")


# ---- hotel_fuzz: [op][int16 header][uint8 n][body]; op 0 is Alice's connection, 0x80 Bob's, 0x40 Carol's; 4 answers the oldest
# Redis query, 5 raw, 6 tick, 7 housekeeping ----
def pkt(header, body=b"", bob=False, carol=False):
    assert len(body) < 256
    return bytes([0x80 if bob else 0x40 if carol else 0]) + struct.pack(">HB", IN[header], len(body)) + body


TICK, HOUSEKEEPING = b"\x06", b"\x07"
DOWN, GOOD = b"\x04\x00", b"\x04\x01"  # Redis down for the oldest query; the catalog's answer
SETTLE = b"\x04\x03"  # every query waiting, and what their answers ask, the catalog's answer


def fuzzed_bulk(text):  # the oldest query answered with one bulk reply per command (here: one command)
    b = text.encode()
    assert len(b) < 256
    return b"\x04\x02\x04" + bytes([len(b)]) + b


ANSWER_ALL = GOOD * 8  # what logging in and the packets before asked; answering when nothing waits does nothing
ALICE, BOB, ROOM = 1, 2, 1  # a fresh hotel's ids for the two users and Alice's room

hotel = {
    "room_walk_chat": b"".join([
        pkt("GET_GUEST_ROOM", i32(ROOM, 0, 1)),
        pkt("ROOM_ENTER", i32(ROOM) + s("")), pkt("FURNITURE_ALIASES"), pkt("ROOM_ENTRY_DATA"),
        pkt("ROOM_ENTER", i32(ROOM) + s(""), bob=True), pkt("ROOM_ENTRY_DATA", bob=True),
        pkt("WALK", i32(3, 3)), TICK, TICK, TICK, pkt("WALK", i32(6, 0), bob=True), TICK, TICK,
        pkt("START_TYPING"), pkt("TALK", s("hello :)") + i32(0)), pkt("STOP_TYPING"),
        pkt("SHOUT", s("HEY") + i32(1)), pkt("WHISPER", s("Bob psst") + i32(0)),
        pkt("DANCE", i32(2)), pkt("ACTION", i32(1)), pkt("SIGN", i32(7)), pkt("SIT", i32(1)), pkt("LOOK_AT", i32(1, 1)),
        TICK, pkt("HOTEL_VIEW"), TICK, HOUSEKEEPING,
    ]),
    # Alice's furniture: the definitions from Redis, Redis down, then made-up replies; and an inventory asked for twice at once.
    "inventory": b"".join([
        ANSWER_ALL, pkt("REQUEST_INVENTORY_ITEMS"), GOOD, pkt("REQUEST_INVENTORY_ITEMS"), DOWN,
        pkt("REQUEST_INVENTORY_ITEMS"), b"\x04\x02" + b"\x05\x03" + b"\x04\x01x" * 3, pkt("REQUEST_INVENTORY_ITEMS"),
        pkt("REQUEST_INVENTORY_ITEMS"), GOOD, GOOD,
    ]),
    "navigator": b"".join([
        pkt("REQUEST_NAVIGATOR_INIT"), pkt("GET_USER_FLAT_CATS"), pkt("GET_USER_EVENT_CATS"),
        pkt("NAVIGATOR_SEARCH", s("myworld_view") + s("")), pkt("NAVIGATOR_SEARCH", s("hotel_view") + s("owner:Alice")),
        pkt("NAVIGATOR_SAVED_SEARCH_ADD", s("hotel_view") + s("fuzz")), pkt("NAVIGATOR_SAVED_SEARCH_DELETE", i32(1)),
        pkt("NAVIGATOR_SETTINGS_SAVE", i32(10, 20, 300, 400) + b"\x00\x01"),
        pkt("NAVIGATOR_LIST_COLLAPSE", s("official")), pkt("NAVIGATOR_LIST_OPEN", s("official")),
        pkt("NAVIGATOR_LIST_MODE", s("official") + i32(1)),
        pkt("CAN_CREATE_ROOM"), pkt("CREATE_ROOM", s("Second") + s("another") + s("fuzz_model") + i32(1, 10, 0)),
        pkt("ROOM_ENTER", i32(2) + s("")), pkt("ROOM_ENTRY_DATA"), pkt("DELETE_ROOM", i32(2)), TICK,
    ]),
    "messenger": b"".join([
        pkt("REQUEST_FRIENDS_INIT"), pkt("REQUEST_FRIEND", s("Bob")), pkt("FRIEND_REQUESTS", bob=True),
        pkt("ACCEPT_FRIEND_REQUESTS", i32(1, ALICE), bob=True), pkt("FRIEND_PRIVATE_MESSAGE", i32(BOB) + s("hi Bob")),
        pkt("CHANGE_RELATION", i32(BOB, 1)), pkt("SEARCH_USER", s("Bo")), HOUSEKEEPING,
        pkt("REMOVE_FRIENDS", i32(1, BOB)), pkt("REQUEST_FRIEND", s("Alice"), bob=True),
        pkt("DECLINE_FRIEND_REQUESTS", b"\x00" + i32(1, BOB)),
    ]),
    # Rooms on models from Redis: created (HEXISTS, HGET category), entered (HGET the model; RoomEntry), walked in.
    "catalog": b"".join([
        ANSWER_ALL,
        pkt("GET_USER_FLAT_CATS"), GOOD, pkt("NAVIGATOR_SEARCH", s("hotel_view") + s("")), GOOD,
        pkt("CREATE_ROOM", s("Big room") + s("on model_big") + s("model_big") + i32(1, 25, 0)), GOOD,
        pkt("CREATE_ROOM", s("Small") + s("") + s("model_a") + i32(2, 10, 1), bob=True), GOOD,
        pkt("ROOM_ENTER", i32(2) + s("")), GOOD, GOOD, pkt("ROOM_ENTRY_DATA"),
        pkt("ROOM_ENTER", i32(2) + s(""), bob=True), GOOD, GOOD, pkt("ROOM_ENTRY_DATA", bob=True),
        pkt("WALK", i32(20, 20)), TICK * 8, pkt("WALK", i32(2, 2), bob=True), TICK * 8,
        pkt("ROOM_ENTER", i32(3) + s("")), GOOD, GOOD, pkt("ROOM_ENTRY_DATA"), pkt("WALK", i32(4, 4)), TICK * 4,
        pkt("REQUEST_ACHIEVEMENTS"), GOOD, pkt("REQUEST_FRIEND", s("Bob")),
        pkt("ACCEPT_FRIEND_REQUESTS", i32(1, ALICE), bob=True), GOOD, GOOD, HOUSEKEEPING,
        pkt("CREATE_ROOM", s("Staff") + s("") + s("model_a") + i32(3, 10, 0)), GOOD,
        pkt("CREATE_ROOM", s("Nowhere") + s("") + s("no_such_model") + i32(1, 10, 0)), GOOD,
    ]),
    # Parsers on what Redis hands them: a heightmap, a category, an achievement; and Redis down halfway.
    "catalog_fuzzed": b"".join([
        ANSWER_ALL,
        pkt("CREATE_ROOM", s("Odd") + s("") + s("model_a") + i32(1, 25, 0)), GOOD,
        pkt("ROOM_ENTER", i32(2) + s("")), fuzzed_bulk("2|1|4|0|x00\r\n0a0\r\n000x\r\n"), GOOD, pkt("ROOM_ENTRY_DATA"),
        pkt("ROOM_ENTER", i32(2) + s(""), bob=True), fuzzed_bulk("9|9|0|0|00\r\n00"), GOOD,
        pkt("GET_USER_FLAT_CATS"), fuzzed_bulk("1|25|0|1|0|1|x"),
        pkt("REQUEST_ACHIEVEMENTS"), fuzzed_bulk("1|explore|1:1:10:0:10,"),
        pkt("ROOM_ENTER", i32(1) + s("")), DOWN, pkt("ROOM_ENTER", i32(2) + s("")), DOWN, DOWN,
        pkt("CREATE_ROOM", s("Late") + s("") + s("model_big") + i32(1, 25, 0)), pkt("HOTEL_VIEW"), GOOD,
    ]),
    # The shop (fake_redis.hpp's shop_reply): the index, pages, and buying what can be bought and what cannot, a second apart.
    "shop": b"".join([
        ANSWER_ALL, pkt("REQUEST_CATALOG_MODE", s("NORMAL")), GOOD, pkt("REQUEST_CATALOG_PAGE", i32(3, -1) + s("NORMAL")), GOOD,
        GOOD, pkt("REQUEST_CATALOG_PAGE", i32(1, -1) + s("NORMAL")), GOOD, pkt("REQUEST_CATALOG_PAGE", i32(4, -1) + s("NORMAL")),
        GOOD, pkt("REQUEST_GIFT_CONFIGURATION"), GOOD, pkt("REQUEST_DISCOUNT"),
        pkt("CATALOG_BUY_ITEM", i32(3, 10) + s("") + i32(1)), GOOD, HOUSEKEEPING * 2,
        pkt("CATALOG_BUY_ITEM", i32(3, 11) + s("") + i32(1)), GOOD, GOOD, HOUSEKEEPING * 2,
        pkt("CATALOG_BUY_ITEM", i32(3, 10) + s("") + i32(6)), GOOD, HOUSEKEEPING * 2,
        pkt("CATALOG_BUY_ITEM", i32(3, 12) + s("") + i32(1)), GOOD, HOUSEKEEPING * 2,
        pkt("CATALOG_BUY_ITEM", i32(-1, 13) + s("") + i32(1)), GOOD, HOUSEKEEPING * 2,
        pkt("CATALOG_BUY_ITEM", i32(3, 14) + s("") + i32(1)), GOOD, HOUSEKEEPING * 2,
        pkt("CATALOG_BUY_ITEM", i32(3, 14) + s("") + i32(1)), GOOD, HOUSEKEEPING * 2,
        pkt("CATALOG_BUY_ITEM", i32(3, 15) + s("") + i32(1)), GOOD, HOUSEKEEPING * 2,
        pkt("CATALOG_BUY_ITEM", i32(4, 10) + s("") + i32(1)), GOOD,
        pkt("CATALOG_BUY_ITEM", i32(3, 11) + s("") + i32(1), bob=True), pkt("CATALOG_BUY_ITEM", i32(3, 10) + s("") + i32(1), bob=True),
        GOOD, DOWN, pkt("REQUEST_INVENTORY_ITEMS"), GOOD,
    ]),
    "user": b"".join([
        pkt("USER_DATA_REQUEST"), pkt("REQUEST_CREDITS"), pkt("REQUEST_ACHIEVEMENTS"), pkt("REQUEST_USER_CLUB", s("habbo_club")),
        HOUSEKEEPING, b"\x05\x06" + i32(2) + b"\x00\x00", b"\x05\x00",
    ]),
}


# ---- api_fuzz: op % 5: 0 HTTP [method][path][auth][uint8 n][body][claimed], 1 open, 2 send [uint16 n][text], 3 close, 4 time ----
def http(method, path, auth, body=b"", claimed_real=True):
    return bytes([0, method, path, auth, len(body)]) + body + (b"\x01" if claimed_real else b"\x00\x10")


def ws(kind, conn, text=b""):
    op = kind + 5 * (conn - 1)
    return bytes([op]) + (struct.pack(">H", len(text)) + text if kind == 2 else b"")


GET, POST = 0, 1
LOGIN, REGISTER, SESSION, LOGOUT, HEALTH, PAGE = range(6)
NO_AUTH, BEARER = 0, 1


def body(d):
    return json.dumps(d).encode()


api = {
    "login_and_session": b"".join([
        http(POST, LOGIN, NO_AUTH, body({"username": "Fuzzer", "password": "fuzzer password", "ttl_s": 60})),
        http(POST, LOGIN, NO_AUTH, body({"username": "Fuzzer", "password": "wrong password"})),
        http(POST, LOGIN, NO_AUTH, body({"username": "fuzzer", "password": "fuzzer password"})),
        http(GET, SESSION, BEARER), http(GET, HEALTH, NO_AUTH), http(GET, PAGE, NO_AUTH), http(POST, LOGOUT, BEARER),
        http(GET, SESSION, BEARER), bytes([4, 40]),
    ]),
    "register": b"".join([
        http(POST, REGISTER, NO_AUTH, body({"username": "New-One", "password": "long enough"})),
        http(POST, REGISTER, NO_AUTH, body({"username": "NEW-ONE", "password": "long enough"})),
        http(POST, REGISTER, NO_AUTH, body({"username": "ab", "password": "long enough"})),
        http(POST, REGISTER, NO_AUTH, b"{not json", claimed_real=False),
    ]),
    "websocket": b"".join([
        ws(1, 1), ws(2, 1, body({"type": "auth", "token": "0" * 64})), ws(1, 2),
        ws(2, 2, body({"type": "echo", "data": "x"})), ws(2, 2, body({"type": "broadcast", "data": "y"})),
        bytes([4, 6]), ws(3, 1), ws(2, 2, b""), ws(3, 2),
    ]),
}


# ---- persist_fuzz: [0] user JSON, [1] room JSON, [2] a load: its replies cut at 0x00, items at '\n' ----
user = {"username": "Alice", "look": "hd-180-1", "motto": "saved", "gender": "F", "home_room": 1, "credits": 99, "pixels": 5,
        "points": 1, "respect_received": 2, "respect_given": 1, "respect_to_give": 3, "pet_respect_to_give": 3,
        "allow_name_change": False, "rank": 7, "achievement_score": 40, "achievements": [[9, 4], [12, 1]],
        "currencies": [[0, 10], [5, 30]], "badges": [{"id": 3, "code": "ACH_Test1", "slot": 1}],
        "items": [{"id": 4, "definition": 30, "extradata": "0"}, {"id": 9, "definition": 1, "extradata": "FFFF33"},
                  {"id": 12, "definition": 1627, "extradata": "1", "limited_number": 3, "limited_stack": 100}]}
room = {"owner_id": 1, "owner_name": "Alice", "name": "Den", "description": "a room", "model": "model_a", "state": 2,
        "password": "pw", "users_max": 10, "category": 2, "trade_mode": 1, "score": 3, "tags": ["one", "two"],
        "paper_floor": "0.0", "paper_wall": "0.0", "paper_landscape": "0.0", "wall_thickness": 0, "floor_thickness": 0,
        "wall_height": -1, "hide_wall": False, "allow_pets": False, "mute_option": 0, "kick_option": 0, "ban_option": 0,
        "chat_mode": 0, "chat_weight": 1, "chat_speed": 1, "chat_distance": 50, "chat_protection": 2}
persist = {
    "user": b"\x00" + json.dumps(user).encode(),
    "room": b"\x01" + json.dumps(room).encode(),
    "load": b"\x02" + SAVED_WORLD,  # the world hotel_fuzz starts in, above
}


# ---- items_fuzz: [0][n][ids] a fetch, [1][mode] Redis answers, [2][which] a holder lets go, [3][int32 id][base][24 fields] a parse
def fetch(*ids):
    return bytes([0, len(ids)]) + bytes(ids)


I_DOWN, I_GOOD, I_FUZZED = b"\x01\x00", b"\x01\x01", b"\x01\x02"
FIELDS = 24
items_seeds = {
    # The catalog's definitions, fetched, held, fetched again from the cache, then let go and fetched once more.
    "fetch": b"".join([fetch(1, 2, 3, 1, 9), I_GOOD, fetch(4, 5, 7, 2), I_GOOD, fetch(1, 4), b"\x02\x00", b"\x02\x00",
                       fetch(3), fetch(3), I_GOOD, I_GOOD, b"\x02\x00"]),
    # Redis down, and replies that are not definitions.
    "down_and_fuzzed": b"".join([fetch(1, 2), I_DOWN, fetch(3), I_FUZZED + b"\x05\x02\x04\x01x\x00", fetch(4), I_FUZZED + b"\x00"]),
    # Parses: the catalog's furni:3 (multiheight) as it is, then with its stack_height and its vending_ids made up.
    "parse": b"".join([
        b"\x03" + i32(30) + b"\x02" + b"\x00" * FIELDS,
        b"\x03" + i32(31) + b"\x02" + b"\x00" * 6 + b"\x01\x040.00" + b"\x00" * 11 + b"\x01\x044;+7" + b"\x00" * 5,
        b"\x03" + i32(32) + b"\x03" + b"\x00" * 6 + b"\x01\x03nan" + b"\x00" * 17,
    ]),
}

# ---- catalog_fuzz: [0] an index, [1] an offer line, [2] a page, [3] a price; a line is [uint8 n][n bytes], 0xFF for a tab ----
def line(text):
    b = text.replace("\t", "\xff").encode("latin-1")
    assert len(b) < 256
    return bytes([len(b)]) + b


def lines(*ls):  # one chunk
    return bytes([len(ls)]) + b"".join(line(x) for x in ls)


OFFER = "10\t3\tchair\t2\t0\t0\t1\t0\t0\t1\t1\t-1\t\t2\t1\ts\t10\tchair_norja\tdefault\t0\t0"
LTD = "11\t3\twallpaper_single_7\t5\t0\t0\t1\t3\t0\t0\t1\t-1\t\t2\t1\tI\t10\twallpaper\tdefault\t0\t0"
catalog_seeds = {
    # An index as load_catalog.py writes one, for a member and for staff with club.
    "index": b"".join([
        b"\x00\x01\x00\x02",
        lines("0\t1\t1\t1\t1\t0\t1\tfront_page\tFront\t", "0\t2\t1\t1\t1\t0\t2\tfurni\tFurni\t", "1\t3\t1\t1\t1\t0\t3\tc\tC\t9,8"),
        lines("1\t4\t1\t1\t7\t1\t4\tstaff\tStaff\t", "2\t5\t1\t1\t1\t0\t5\tunder\tUnder\t", "0\t6\t0\t1\t1\t0\t6\th\tH\t"),
        b"\x00\x07\x01\x01", lines("0\t1\t1\t1\t1\t0\t1\tfront_page\tFront\t", "3\t9\t1\t1\t1\t0\t1\tdeep\tDeep\t"),
    ]),
    # Offers: furniture, a limited wallpaper with more sold than made, a purchase entry.
    "offers": b"".join([b"\x01" + line(OFFER) + i32(0), b"\x01" + line(LTD) + i32(5), b"\x01" + line("7\tdefault_3x3\t" + OFFER) + i32(0)]),
    # Pages: the front page ("@" picks frontpage) with featured slots, a page of offers, and one whose rank does not parse.
    "pages": b"".join([
        b"\x02\x02\x00" + line("@") + b"\x05" + line("head") + b"\x01" + lines(OFFER, LTD)
        + line("1\tPets\tp.png\t0\tpets\t-1#2\tPage\tq.png\t1\t3\t5") + i32(10),
        b"\x02\x01\x08" + line("a||b") + b"\x02" + lines(OFFER) + lines(LTD) + line("") + i32(-1),
        b"\x02\x01\x01" + line("x") + b"\x00" + line("") + i32(0),
    ]),
    "prices": b"".join([b"\x03" + i32(3, 6) + b"\x01", b"\x03" + i32(3, 100) + b"\x01", b"\x03" + i32(2147483647, 2147483647) + b"\x01",
                        b"\x03" + i32(-5, 7) + b"\x00"]),
}

# ---- hotel_fuzz: a session for each module, in the world (world.inc): all three in Alice's room first ----
def i8(*vs):
    return bytes(vs)


def enter(**who):
    return pkt("ROOM_ENTER", i32(ROOM) + s(""), **who) + SETTLE + pkt("ROOM_ENTRY_DATA", **who) + SETTLE


def say(line, bob=False, carol=False):
    return pkt("TALK", s(line) + i32(0), bob=bob, carol=carol) + SETTLE


IN_ROOM = SETTLE + enter() + enter(bob=True) + enter(carol=True) + TICK
I = ITEM  # the world's placed items, by name
INV = {name: 3000 + n for n, (_, name, _) in enumerate(WORLD_FURNI)}  # Alice's kept furniture, one of each, by name
PET, HORSE_PET, PLANT_PET, GNOME_PET, PUPPY = 1, 2, 3, 4, 5
BARTENDER, ROBO = 1, 2
GROUP, THREAD = 1, 1
# Units in Alice's room, as it loads and they come in: the three pets in it and Frank first, then Alice, Bob and Carol.
ALICE_UNIT, BOB_UNIT, CAROL_UNIT = 4, 5, 6


def wired_save(kind, item, ints=(), text="", items=(), delay=None):
    body = i32(item, len(ints), *ints) + s(text) + i32(len(items), *items)
    if delay is not None:
        body += i32(delay)
    return pkt(kind, body + i32(0))


hotel.update({
    "world_trading": IN_ROOM + b"".join([
        HOUSEKEEPING * 11, pkt("TRADE_OPEN", i32(BOB_UNIT)), SETTLE, pkt("TRADE_OFFER", i32(INV["chair"])),
        pkt("TRADE_OFFER_MANY", i32(2, INV["lamp"], INV["dice"])), pkt("TRADE_OFFER", i32(4000), bob=True),
        pkt("TRADE_TAKE_BACK", i32(INV["dice"])), pkt("TRADE_ACCEPT"), pkt("TRADE_ACCEPT", bob=True), TICK,
        pkt("TRADE_CONFIRM"), pkt("TRADE_CONFIRM", bob=True), SETTLE, pkt("REQUEST_INVENTORY_ITEMS", bob=True), SETTLE,
        HOUSEKEEPING * 11, pkt("TRADE_OPEN", i32(ALICE_UNIT), bob=True), SETTLE, pkt("TRADE_UNACCEPT"), pkt("TRADE_CANCEL", bob=True), pkt("TRADE_CLOSE"),
    ]),
    "world_marketplace": IN_ROOM + b"".join([
        pkt("GET_MARKETPLACE_CONFIG"), SETTLE, pkt("MARKET_CAN_SELL"), SETTLE, pkt("MARKET_SELL", i32(20, 0, INV["chair"])),
        SETTLE, pkt("MARKET_OWN_OFFERS"), pkt("MARKET_OFFERS", i32(-1, -1) + s("") + i32(1)), SETTLE,
        pkt("MARKET_BUY", i32(1)), SETTLE, pkt("MARKET_BUY", i32(2), bob=True), SETTLE,
        pkt("MARKET_ITEM_STATS", i32(1, 10)), SETTLE, pkt("MARKET_TAKE_BACK", i32(2)), pkt("MARKET_REDEEM", bob=True), SETTLE,
    ]),
    "world_pets": IN_ROOM + b"".join([
        pkt("PETS_INVENTORY"), SETTLE, pkt("PET_INFO", i32(PET)), SETTLE, pkt("PET_TRAINING_PANEL", i32(PET)),
        pkt("TALK", s("Rex sit") + i32(0)), TICK * 4, pkt("PET_RESPECT", i32(PET), bob=True), pkt("PET_PLACE", i32(PUPPY, 2, 9)),
        SETTLE, pkt("PET_MOVE", i32(PUPPY, 3, 9, 2)), pkt("PET_RIDE_SETTINGS", i32(HORSE_PET)), pkt("PET_RIDE", i32(HORSE_PET) + i8(1)),
        TICK * 3, pkt("WALK", i32(6, 9)), TICK * 4, pkt("PET_RIDE", i32(HORSE_PET) + i8(0)), pkt("PET_REMOVE_SADDLE", i32(HORSE_PET)),
        pkt("PET_TOGGLE_BREEDING", i32(PLANT_PET)), pkt("PET_BREED", i32(0, PET, PUPPY)), SETTLE,
        pkt("PET_COMPOST", i32(PLANT_PET)), pkt("PET_PALETTES", s("a0 pet0")), SETTLE, pkt("PET_NAME_CHECK", s("Doggo")), SETTLE,
        pkt("PET_PICKUP", i32(PUPPY)), pkt("PET_PICKUP", i32(PET), bob=True), TICK * 6, HOUSEKEEPING,
    ]),
    "world_bots": IN_ROOM + b"".join([
        pkt("BOT_INVENTORY"), pkt("BOT_PLACE", i32(ROBO, 2, 10)), SETTLE, pkt("BOT_SETTINGS", i32(ROBO, 2)),
        pkt("BOT_SAVE_SETTINGS", i32(ROBO, 2) + s("hello;#;bye;#;true;#;10;#;false")), pkt("BOT_SAVE_SETTINGS", i32(ROBO, 5) + s("Roberta")),
        pkt("BOT_SAVE_SETTINGS", i32(ROBO, 4) + s("")), pkt("BOT_SAVE_SETTINGS", i32(ROBO, 3) + s("")),
        pkt("TALK", s("Frank a drink please") + i32(0), bob=True), TICK * 6, pkt("BOT_PICKUP", i32(ROBO)),
        pkt("BOT_PICKUP", i32(BARTENDER), carol=True), TICK, HOUSEKEEPING,
    ]),
    "world_wired": IN_ROOM + b"".join([
        pkt("TOGGLE_FLOOR_ITEM", i32(1500, 0)), SETTLE,
        wired_save("WIRED_TRIGGER_SAVE", 1500, (0,), "hi there"), wired_save("WIRED_CONDITION_SAVE", 1505, (1, 5)),
        wired_save("WIRED_EFFECT_SAVE", 1508, (), "", (I["lamp"], I["dice"]), 1), SETTLE,
        pkt("TALK", s("hi there") + i32(0)), TICK * 3, pkt("TALK", s("hello") + i32(0), bob=True), TICK * 3,
        pkt("WALK", i32(*tiles[2])), TICK * 6, pkt("TOGGLE_FLOOR_ITEM", i32(I["lamp"], 0)), TICK * 6, HOUSEKEEPING,
        pkt("HOTEL_VIEW", bob=True), enter(bob=True), TICK * 4,
    ]),
    "world_furniture": IN_ROOM + b"".join([
        pkt("REQUEST_INVENTORY_ITEMS"), SETTLE, pkt("ROLL_DICE", i32(I["dice"])), TICK * 4, pkt("CLOSE_DICE", i32(I["dice"])),
        pkt("SPIN_COLOR_WHEEL", i32(I["wheel"])), TICK * 6, pkt("TOGGLE_FLOOR_ITEM", i32(I["lamp"], 0)),
        pkt("TOGGLE_FLOOR_ITEM", i32(I["gate"], 0)), pkt("TOGGLE_FLOOR_ITEM", i32(I["fridge"], 0)), TICK * 8,
        pkt("TOGGLE_FLOOR_ITEM", i32(I["lift"], 0)), pkt("STACK_HELPER_HEIGHT", i32(I["helper"], 150)),
        pkt("MANNEQUIN_SAVE_LOOK", i32(I["dummy"])), pkt("MANNEQUIN_SAVE_NAME", i32(I["dummy"]) + s("Manny")),
        pkt("ROOM_BACKGROUND", i32(I["toner"], 100, 100, 100)), pkt("MOODLIGHT_SETTINGS"),
        pkt("MOODLIGHT_SAVE_SETTINGS", i32(1, 0) + s("#FF0000") + i32(200) + i8(1)), pkt("MOODLIGHT_TURN_ON"),
        pkt("POSTIT_REQUEST_DATA", i32(I["note"])), pkt("POSTIT_SAVE_DATA", i32(I["note"]) + s("9CCEFF") + s("new text")),
        pkt("RENT_SPACE", i32(I["space"]), bob=True), pkt("TOGGLE_FLOOR_ITEM", i32(I["egg"], 0)),
        pkt("PLACE_ITEM", s(f"{INV['chair']} 1 10 2")), SETTLE, pkt("MOVE_FLOOR_ITEM", i32(INV["chair"], 2, 10, 4)),
        pkt("PLACE_ITEM", s(f"{INV['note']} :w=0,5 l=12,30 r")), SETTLE, pkt("PICKUP_ITEM", i32(2, INV["chair"])),
        pkt("WALK", i32(*tiles[0])), TICK * 6, pkt("SIT", i32(1)), pkt("WALK", i32(*tiles[ [f[0] for f in FURNITURE].index("roller")])),
        TICK * 8, pkt("REDEEM_ITEM", i32(I["trophy"])),
        pkt("WALK", i32(*tiles[[f[0] for f in FURNITURE].index("CF_10")])), TICK * 6,
        pkt("REDEEM_ITEM", i32(I["CF_10"])), pkt("OPEN_PRESENT", i32(I["present"])), TICK * 4, SETTLE,
        pkt("POSTIT_PLACE", i32(INV["note"]) + s(":w=0,6 l=14,30 r")), SETTLE, pkt("POSTIT_DELETE", i32(INV["note"])),
        pkt("TOGGLE_FLOOR_ITEM", i32(I["fridge"], 0), bob=True), TICK * 12, pkt("TOGGLE_FLOOR_ITEM", i32(I["tap"], 0), bob=True),
        TICK * 12, pkt("GIVE_HAND_ITEM", i32(2)), pkt("DROP_HAND_ITEM", bob=True),
        pkt("YOUTUBE_GET_PLAYLISTS", i32(I["tv"])), pkt("GET_OCCUPIED_TILES"), pkt("GET_ROOM_ENTRY_TILE"), HOUSEKEEPING,
    ]),
    "world_jukebox_crafting_recycler": IN_ROOM + b"".join([
        pkt("JUKEBOX_GET_USER_DISKS"), SETTLE, pkt("JUKEBOX_ADD_DISK", i32(INV["disc"], 0)), SETTLE, pkt("JUKEBOX_GET_PLAYLIST"),
        SETTLE, pkt("TOGGLE_FLOOR_ITEM", i32(I["jukebox"], 0)), SETTLE, pkt("JUKEBOX_GET_NOW_PLAYING"),
        pkt("JUKEBOX_SONG_INFO", i32(1, 1)), SETTLE, pkt("JUKEBOX_SONG_ID", s("track_one") + i32(0)), SETTLE, TICK * 4,
        pkt("JUKEBOX_REMOVE_DISK", i32(0)), pkt("GET_CRAFTABLE_PRODUCTS", i32(I["altar"])), SETTLE, pkt("GET_CRAFTING_RECIPE", s("lamp_recipe")), SETTLE,
        pkt("GET_CRAFTING_RECIPES_AVAILABLE", i32(I["altar"], 3, INV["chair"], 3900, INV["rug"])), SETTLE,
        pkt("CRAFT_SECRET", i32(I["altar"], 3, INV["chair"], 3900, INV["rug"])), SETTLE, pkt("CRAFT", i32(I["altar"]) + s("lamp_recipe")),
        SETTLE, pkt("GET_RECYCLER_STATUS"), pkt("GET_RECYCLER_PRIZES"), SETTLE, pkt("RECYCLE", i32(2, INV["dice"], INV["wheel"])),
        SETTLE, pkt("GET_TALENT_TRACK", s("citizenship")), SETTLE, pkt("GET_TALENT_TRACK_LEVEL", s("helper")), SETTLE,
    ]),
    "world_groups_forums": IN_ROOM + b"".join([
        pkt("GROUP_INFORMATION", i32(GROUP) + i8(1)), pkt("GROUP_MEMBERS", i32(GROUP, 0) + s("") + i32(0)), pkt("GROUP_JOIN", i32(GROUP), bob=True),
        pkt("GROUP_MEMBERSHIP_ACCEPT", i32(GROUP, 2)), pkt("GROUP_ADMIN_GIVE", i32(GROUP, 2)), pkt("GROUP_FAVORITE", i32(GROUP), bob=True),
        pkt("GROUP_SETTINGS", i32(GROUP)), pkt("GROUP_BADGE_PARTS"), SETTLE, pkt("GROUP_BUY_DATA"), SETTLE,
        pkt("GROUP_SAVE_INFORMATION", i32(GROUP) + s("Fuzzers!") + s("still")), pkt("GROUP_SAVE_COLORS", i32(GROUP, 1, 1)),
        pkt("GROUP_SAVE_BADGE", i32(GROUP, 3, 1, 1, 0, 1, 1, 4)), SETTLE, pkt("GROUP_SAVE_PREFERENCES", i32(GROUP, 1) + i8(0)),
        pkt("GROUP_FURNI_INFO", i32(I["gflag"], GROUP)), pkt("GUILD_MEMBERSHIPS"), pkt("GET_HABBO_GROUP_BADGES"),
        pkt("FORUM_LIST", i32(2, 0, 20)), pkt("FORUM_DATA", i32(GROUP)), pkt("FORUM_THREADS", i32(GROUP, 0, 20)),
        pkt("FORUM_POSTS", i32(GROUP, THREAD, 0, 20)), pkt("FORUM_POST", i32(GROUP, THREAD) + s("") + s("a reply to the first"), bob=True),
        pkt("FORUM_POST", i32(GROUP, 0) + s("A new thread") + s("the first post of it")), pkt("FORUM_MODERATE_POST", i32(GROUP, THREAD, 1, 20)),
        pkt("FORUM_MODERATE_THREAD", i32(GROUP, THREAD, 10), carol=True), pkt("FORUM_UPDATE_THREAD", i32(GROUP, THREAD) + i8(0, 1)),
        pkt("FORUM_SETTINGS", i32(GROUP, 1, 1, 1, 2)), pkt("CALL_FOR_HELP_FROM_FORUM_POST", i32(GROUP, THREAD, 1, 1) + s("rude"), bob=True),
        pkt("GROUP_REMOVE_MEMBER", i32(GROUP, 2)), pkt("GROUP_CONFIRM_REMOVE_MEMBER", i32(GROUP, 3)),
        pkt("GROUP_BUY", s("Second") + s("") + i32(ROOM, 1, 1, 3, 1, 1, 0)), SETTLE, pkt("GROUP_DELETE", i32(GROUP)), SETTLE, HOUSEKEEPING,
    ]),
    "world_moderation": IN_ROOM + b"".join([
        pkt("TALK", s("bad words here") + i32(0), bob=True), pkt("CALL_FOR_HELP", s("help me") + i32(4, 1, ROOM, 0), bob=True),
        pkt("MODTOOL_PICK_TICKETS", i32(1, 1) + i8(0), carol=True), pkt("MODTOOL_TICKET_CHATLOG", i32(1), carol=True),
        pkt("MODTOOL_USER_INFO", i32(2), carol=True), pkt("MODTOOL_ROOM_INFO", i32(ROOM), carol=True),
        pkt("MODTOOL_ROOM_CHATLOG", i32(0, ROOM), carol=True), pkt("MODTOOL_USER_CHATLOG", i32(2), carol=True),
        pkt("MODTOOL_ROOM_VISITS", i32(2), carol=True), pkt("MODTOOL_MESSAGE", i32(2) + s("behave") + i32(0), carol=True),
        pkt("MODTOOL_SANCTION_ALERT", i32(2) + s("warned") + i32(4), carol=True),
        pkt("MODTOOL_SANCTION_MUTE", i32(2) + s("muted") + i32(4), carol=True), pkt("TALK", s("can I talk") + i32(0), bob=True),
        pkt("MODTOOL_ROOM_ALERT", i32(0) + s("everyone calm") + s(""), carol=True),
        pkt("MODTOOL_MODERATE_ROOM", i32(ROOM, 0, 1, 0), carol=True), pkt("MODTOOL_CLOSE_TICKETS", i32(2, 1, 1), carol=True),
        pkt("ROOM_GIVE_RIGHTS", i32(2)), pkt("ROOM_RIGHTS_LIST", i32(ROOM)), pkt("ROOM_MUTE_USER", i32(2, ROOM, 2)),
        pkt("ROOM_KICK", i32(2)), pkt("ROOM_BAN", i32(2, ROOM) + s("RWUAM_BAN_USER_HOUR")), pkt("ROOM_BAN_LIST", i32(ROOM)),
        pkt("ROOM_UNBAN", i32(2, ROOM)), pkt("MODTOOL_SANCTION_BAN", i32(2) + s("gone") + i32(4, 1) + i8(0), carol=True),
        pkt("MODTOOL_KICK", i32(2) + s("out") + i32(4), carol=True), pkt("SANCTION_STATUS", bob=True), HOUSEKEEPING,
    ]),
    "world_guides": IN_ROOM + b"".join([
        pkt("GUIDE_ON_DUTY", i8(1, 1, 1, 1), carol=True), pkt("GUIDE_REQUEST_HELP", i32(1) + s("lost")), TICK,
        pkt("GUIDE_DECIDES", i8(1), carol=True), pkt("GUIDE_TYPING", i8(1)), pkt("GUIDE_MESSAGE", s("where is it")),
        pkt("GUIDE_MESSAGE", s("over there"), carol=True), pkt("GUIDE_GET_REQUESTER_ROOM", carol=True),
        pkt("GUIDE_INVITE_REQUESTER", carol=True), pkt("GUIDE_RESOLVED", carol=True), pkt("GUIDE_FEEDBACK", i8(1)),
        pkt("GUIDE_REPORTING_STATUS", bob=True), pkt("REPORT_BULLY", i32(1, ROOM), bob=True), TICK * 4,
        pkt("GUARDIAN_ACCEPT", i8(1), carol=True), pkt("GUARDIAN_VOTE", i32(0), carol=True), TICK * 4,
        pkt("AMBASSADOR_ALERT", i32(2), carol=True), pkt("AMBASSADOR_VISIT", i32(ROOM), carol=True), HOUSEKEEPING * 3,
    ]),
    # Alice owns the room, Bob has no rights in it, Carol is an Administrator; each says some of the commands (hotel/commands).
    "world_commands": IN_ROOM + b"".join([
        say(":sit"), say(":stand"), say(":lay"), say(":coords"), say(":coords 4 4"), say(":coords 99 x"), say(":diagonal"), TICK,
        say(":enable 4"), say(":enable 4 Bob"), say(":speed 2"), say(":tradelock Bob No"), say(":tradelock Bob yes"),
        say(":hidewired"), TICK, say(":hidewired"), say(":bots"), say(":mutebots", bob=True), say(":mutepets", bob=True),
        say(":commands"), say(":pickall", bob=True), say(":empty", bob=True), say(":emptybots Yes", bob=True),
        say(":emptypets Yes", bob=True), say(":freezebots"), TICK * 3, say(":handitem 2", carol=True), say(":enable 4 Bob", carol=True),
        say(":empty Yes Bob", carol=True), say(":about"), say(":REPEAT   "), say(":"), say(": sit"), TICK, say(":ejectall"),
        say(":pickall"), SETTLE, say(":reload"), SETTLE, TICK * 2,
    ]),
    # Carol, an Administrator, says the staff's commands (components/hotel_staff), to Alice and Bob, and some to nobody.
    "world_staff_commands": IN_ROOM + b"".join([
        say(":alert Bob behave", carol=True), say(":ha hello", carol=True), say(":roomalert hi", carol=True),
        say(":credits Bob 100", carol=True), say(":pixels Bob 5", carol=True), say(":points Bob 5 0", carol=True),
        say(":badge Bob ADM", carol=True), say(":badge Nobody ADM", carol=True), say(":freeze Bob", carol=True), TICK,
        say(":freeze Bob", carol=True), say(":mute Bob 2", carol=True), say(":unmute Bob", carol=True), say(":roommute", carol=True),
        say(":roommute", carol=True), say(":setmax 30", carol=True), say(":roomdance 2", carol=True), say(":roomeffect 4", carol=True),
        say(":say Bob hi", carol=True), say(":pull Bob", carol=True), say(":push Bob", carol=True), TICK * 2,
        say(":faceless", carol=True), say(":mimic Alice", carol=True), say(":moonwalk", carol=True), say(":fastwalk", carol=True),
        say(":teleport", carol=True), TICK, say(":invisible", carol=True), TICK, say(":invisible", carol=True),
        say(":userinfo Bob", carol=True), say(":staffonline", carol=True), say(":transform", carol=True), say(":summon Bob", carol=True),
        say(":kickall bye", carol=True), TICK * 4, say(":disconnect Bob", carol=True), SETTLE, TICK,
    ]),
    "world_room_settings": IN_ROOM + b"".join([
        pkt("GET_ROOM_SETTINGS", i32(ROOM)), pkt("GET_ROOM_FILTER_WORDS", i32(ROOM)),
        pkt("MODIFY_ROOM_FILTER_WORDS", i32(ROOM) + i8(1) + s("worse")), pkt("ROOM_LIKE", bob=True), pkt("SET_HOME_ROOM", i32(ROOM)),
        pkt("TOGGLE_STAFF_PICK", i32(ROOM), carol=True), pkt("GET_SECONDS_UNTIL", s("2027-01-01 00:00")), pkt("GET_BADGE_BUTTON", s("x")),
        SETTLE, pkt("GAME_CENTER_GET_GAMES"), pkt("GAME_CENTER_GET_GAME_STATUS", i32(3)), pkt("REQUEST_CAMERA_CONFIGURATION"), SETTLE,
        pkt("RENDER_ROOM", i32(1) + b"x"), SETTLE, pkt("SAVE_FLOOR_PLAN", s("00\r00") + i32(0, 0, 2, 0, 0, 0)), SETTLE,
        pkt("DELETE_ROOM", i32(ROOM)), SETTLE, TICK,
    ]),
})

write_world()
print("world: test/fuzz/world.inc")
# hotel_fuzz's dictionary (scripts/fuzz.sh passes test/fuzz/dicts/TARGET.dict to libFuzzer): every header it handles, as a packet
# op starts with them, so a mutation lands on a packet the hotel reads rather than one of 65536 ids it mostly does not.
(ROOT / "test/fuzz/dicts").mkdir(exist_ok=True)
(ROOT / "test/fuzz/dicts/hotel_fuzz.dict").write_text(
    "# Written by test/fuzz/make_seeds.py: the hotel's incoming headers, big-endian, as hotel_fuzz's packet ops carry them.\n"
    + "".join(f'{name.lower()}="\\x{v >> 8:02X}\\x{v & 0xFF:02X}"\n' for name, v in sorted(IN.items(), key=lambda x: x[1])))
# And every command key (the Keys arrays of the members' and the staff's commands), as said: ':' and the key.
COMMAND_KEYS = sorted({k for source in ("components/hotel_commands/arcturus.cpp", "components/hotel_staff/staff.cpp")
                       for keys in re.findall(r"constexpr Keys<\d+> \w+\{([^}]*)\}", (ROOT / source).read_text())
                       for k in re.findall(r'"([^"]+)"', keys)})
with (ROOT / "test/fuzz/dicts/hotel_fuzz.dict").open("a") as f:
    f.write("".join(f'command_{k}=":{k}"\n' for k in COMMAND_KEYS))
print(f"dictionary: test/fuzz/dicts/hotel_fuzz.dict, {len(IN)} headers, {len(COMMAND_KEYS)} command keys")
for target, seeds in (("hotel_fuzz", hotel), ("api_fuzz", api), ("persist_fuzz", persist), ("items_fuzz", items_seeds),
                      ("catalog_fuzz", catalog_seeds)):
    d = OUT / target
    d.mkdir(parents=True, exist_ok=True)
    for name, data in seeds.items():
        (d / name).write_bytes(data)
    print(f"{target}: {len(seeds)} seeds in {d.relative_to(ROOT)}")
