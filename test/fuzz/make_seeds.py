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


# ---- hotel_fuzz: [op][int16 header][uint8 n][body]; op 0 is Alice's connection, 0x80 Bob's; 4 answers the oldest Redis query,
# 5 raw, 6 tick, 7 housekeeping ----
def pkt(header, body=b"", bob=False):
    assert len(body) < 256
    return bytes([0x80 if bob else 0]) + struct.pack(">HB", IN[header], len(body)) + body


TICK, HOUSEKEEPING = b"\x06", b"\x07"
DOWN, GOOD = b"\x04\x00", b"\x04\x01"  # Redis down for the oldest query; the catalog's answer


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


# ---- persist_fuzz: [0] user JSON, [1] room JSON, [2] a load: six replies cut at 0x00, items at '\n' ----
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
account = {"salt": "00" * 16, "hash": "11" * 32, "iterations": 1024}


def items(*xs):
    return "\n".join(str(x) for x in xs).encode()


bob = dict(user, username="Bob", badges=[{"id": 4, "code": "ACH_Test1", "slot": 0}])
persist = {
    "user": b"\x00" + json.dumps(user).encode(),
    "room": b"\x01" + json.dumps(room).encode(),
    "load": b"\x02" + b"\x00".join([
        items("Alice", json.dumps(account), "admin", json.dumps(account)),
        items(1, json.dumps(user), 2, json.dumps(bob)),
        items(1, json.dumps(room)),
        items("1:2", "1:0"),
        items("2:1", 5),
        items("next_user", 10, "next_room", 4),
    ]),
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

for target, seeds in (("hotel_fuzz", hotel), ("api_fuzz", api), ("persist_fuzz", persist), ("items_fuzz", items_seeds),
                      ("catalog_fuzz", catalog_seeds)):
    d = OUT / target
    d.mkdir(parents=True, exist_ok=True)
    for name, data in seeds.items():
        (d / name).write_bytes(data)
    print(f"{target}: {len(seeds)} seeds in {d.relative_to(ROOT)}")
