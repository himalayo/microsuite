#!/usr/bin/env python3
"""End-to-end test of a running server:  python3 scripts/test_poc.py HOST[:PORT] [RCON]

HOST is the board's IP, or localhost:8080 for the Linux server (scripts/linux.sh). Standard library only. With HOTEL_TLS_CA set to a
PEM certificate that HOST's certificate is (or is signed by), everything goes over https and wss instead, checked against it.
RCON may also be unix:PATH, the Linux server's Unix socket; with HOTEL_RCON_SECRET set, a socket's connection gives it first, and
one that gives a wrong secret, or none, is checked to be refused. With RCON, the RCON commands
are tested too: a serial port such as /dev/ttyUSB0 for the board, or tcp:127.0.0.1:2323 for the Linux server.

Or the protocol conformance suite (hotel-conformance) on the board:  python3 scripts/test_poc.py --conformance [SERIAL] [ARG...]

Its esp32-board driver builds this checkout's firmware with secrets of its own (this checkout's Wi-Fi, a Redis it runs, the hotel
loaded from that Redis at boot), flashes it to the board on SERIAL (default /dev/ttyUSB0), and runs every scenario on it, one at a
time, each from its own world. The board's own Redis and secrets are not touched. The reference it is compared with is
Arcturus-Community (ARCTURUS_EMU, its checkout); without it, only the scenarios' own checks run. CONFORMANCE_REFERENCE=aquarium
(with AQUARIUM_EMU) compares with AquariumEmu instead. Needs NITRO_RENDERER (a StormRenderer checkout), Node, Docker and esptool; HOTEL_CONFORMANCE_DIR is the
suite (default ../hotel-conformance), and ARGs go to it, e.g. --test-name-pattern='^login:'. The report is the suite's
.cache/report/summary.md."""
import base64, hashlib, http.client, json, os, re, select, socket, ssl, struct, subprocess, sys, termios, time


def conformance(argv):
    """Runs hotel-conformance with the board as its subject; its exit status"""
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.dirname(here)
    suite = os.environ.get("HOTEL_CONFORMANCE_DIR", os.path.join(os.path.dirname(root), "hotel-conformance"))
    serial = argv[0] if argv and not argv[0].startswith("-") else "/dev/ttyUSB0"
    rest = argv[1:] if argv and not argv[0].startswith("-") else argv
    if not os.path.exists(os.path.join(suite, "run.mjs")):
        sys.exit(f"no hotel-conformance at {suite}: set HOTEL_CONFORMANCE_DIR")
    if not os.environ.get("NITRO_RENDERER"):
        sys.exit("set NITRO_RENDERER to a StormRenderer checkout")
    reference = os.environ.get("CONFORMANCE_REFERENCE", "arcturus")
    checkout = {"arcturus": "ARCTURUS_EMU", "aquarium": "AQUARIUM_EMU"}.get(reference)
    drivers = ["esp32-board"] + ([reference] if checkout and os.environ.get(checkout) else [])
    env = dict(os.environ, ESP32_HOTEL_DIR=root, ESP32_BOARD_SERIAL=serial, CONFORMANCE_SUBJECT="esp32-board",
               CONFORMANCE_REFERENCE=reference, CONFORMANCE_CONCURRENCY="1")  # one board: one hotel at a time
    if not os.path.exists(os.path.join(suite, "node_modules")):
        subprocess.run(["npm", "ci"], cwd=suite, check=True)
    return subprocess.run(["node", "run.mjs", "--drivers=" + ",".join(drivers), *rest], cwd=suite, env=env).returncode


if len(sys.argv) > 1 and sys.argv[1] == "--conformance":
    sys.exit(conformance(sys.argv[2:]))

HOST, _, PORT = sys.argv[1].partition(":")
PORT = int(PORT or 80)
TLS = ssl.create_default_context(cafile=os.environ["HOTEL_TLS_CA"]) if os.environ.get("HOTEL_TLS_CA") else None
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hotel_secrets  # noqa: E402  main/secrets.h, or HOTEL_SECRETS_FILE

SECRETS = hotel_secrets.read()
USER = SECRETS["API_USERNAME"]
PASSWORD = SECRETS["API_PASSWORD"]
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(f"{'PASS' if ok else 'FAIL'}  {name}{'  (' + str(detail) + ')' if detail != '' and not ok else ''}")


def api(method, path, body=None, token=None):
    c = (http.client.HTTPSConnection(HOST, PORT, timeout=10, context=TLS) if TLS
         else http.client.HTTPConnection(HOST, PORT, timeout=10))
    headers = {"Content-Type": "application/json"} if body is not None else {}
    if token:
        headers["Authorization"] = "Bearer " + token
    c.request(method, path, None if body is None else json.dumps(body), headers)
    r = c.getresponse()
    raw = r.read()
    c.close()
    try:
        return r.status, json.loads(raw), r
    except ValueError:
        return r.status, {}, r


def login(ttl=None):
    body = {"username": USER, "password": PASSWORD}
    if ttl:
        body["ttl_s"] = ttl
    return api("POST", "/api/login", body)[1]["token"]


class WS:
    def __init__(self, path="/ws"):
        self.back = []  # frames read ahead and put back (unread), returned first
        self.s = socket.create_connection((HOST, PORT), timeout=10)
        if TLS:
            self.s = TLS.wrap_socket(self.s, server_hostname=HOST)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall((f"GET {path} HTTP/1.1\r\nHost: {HOST}:{PORT}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                        f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
        head = b""
        while b"\r\n\r\n" not in head:
            chunk = self.s.recv(1)
            if not chunk:
                raise ConnectionError("handshake closed")
            head += chunk
        accept = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode()
        self.ok = b" 101 " in head.split(b"\r\n")[0] and accept.encode() in head

    def frame(self, opcode, payload):
        mask = os.urandom(4)
        n = len(payload)
        size = bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack(">H", n)
        self.s.sendall(bytes([0x80 | opcode]) + size + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))

    def send(self, obj):
        self.frame(1, json.dumps(obj).encode())

    def exact(self, n):
        b = b""
        while len(b) < n:
            c = self.s.recv(n - len(b))
            if not c:
                raise ConnectionError("closed")
            b += c
        return b

    def raw(self, timeout=8):
        """the next (opcode, payload); None when the server closed the connection; TimeoutError when nothing came"""
        if self.back:
            return self.back.pop(0)
        self.s.settimeout(timeout)
        try:
            a, b = self.exact(2)
            n = b & 127
            if n == 126:
                n = struct.unpack(">H", self.exact(2))[0]
            elif n == 127:
                n = struct.unpack(">Q", self.exact(8))[0]
            payload = self.exact(n)
            return None if a & 15 == 8 else (a & 15, payload)
        except (ConnectionError, OSError) as e:
            if isinstance(e, TimeoutError):
                raise
            return None

    def unread(self, f):
        """puts f back: the next raw returns it"""
        self.back.insert(0, f)

    def recv(self, timeout=8, skip_ticks=True):
        """the next JSON message; None when the server closed the connection"""
        while True:
            f = self.raw(timeout)
            if f is None:
                return None
            if f[0] == 1:
                m = json.loads(f[1])
                if not (skip_ticks and m.get("type") == "tick"):
                    return m

    def closed(self, timeout=8):
        try:
            while self.recv(timeout) is not None:
                pass
            return True
        except TimeoutError:
            return False

    def close(self):
        self.s.close()


PKT_SECURE_LOGIN = 2419
PKT_SECURE_LOGIN_OK = 2491
PKT_USER_HOME_ROOM = 2875
PKT_USER_EFFECTS_LIST = 340
PKT_EFFECTS_LIST_ADD = 2867
PKT_USER_CLOTHES = 1450
PKT_NEW_USER_IDENTITY = 3738
PKT_USER_DATA_REQUEST = 357
PKT_USER_DATA = 2725
PKT_USER_PERMISSIONS = 411
PKT_AVAILABILITY_STATUS = 2033
PKT_PING = 3928
PKT_ENABLE_NOTIFICATIONS = 3284
PKT_USER_ACHIEVEMENT_SCORE = 1968
PKT_IS_FIRST_LOGIN_OF_DAY = 793
PKT_MYSTERY_BOX_KEYS = 2833
PKT_BUILDERS_CLUB_EXPIRED = 1452
PKT_CFH_TOPICS = 325
PKT_FAVORITE_ROOMS_COUNT = 151
PKT_GAME_CENTER_GAME_LIST = 222
PKT_GAME_CENTER_ACCOUNT_INFO = 2893
PKT_USER_CLUB = 954
PKT_INVENTORY_ACHIEVEMENTS = 2501
PKT_NAVIGATOR_SAVED_SEARCHES = 3984
PKT_REQUEST_ACHIEVEMENTS = 219
PKT_ACHIEVEMENT_LIST = 305
PKT_ACHIEVEMENT_PROGRESS = 2107
PKT_USER_PERKS = 2586
PKT_ME_MENU_SETTINGS = 513
PKT_IN_CLIENT_LINK = 2023
NUX_FIRST_BUBBLE = "helpBubble/add/BOTTOM_BAR_RECEPTION/This is the reception button, it will take you to the hotelview."
FRIEND_LIST_SIZE = 357  # the FriendListSize achievement's id in base_database.sql
PKT_ACHIEVEMENT_UNLOCKED = 806
PKT_ADD_USER_BADGE = 2493
PKT_ADD_HABBO_ITEM = 2103
PKT_REQUEST_INVENTORY_ITEMS = 3150
PKT_INVENTORY_ITEMS = 994
PKT_INVENTORY_REFRESH = 3151
PKT_USER_POINTS = 2275
PKT_REQUEST_CATALOG_MODE = 1195
PKT_CATALOG_MODE = 3828
PKT_CATALOG_PAGES_LIST = 1032
PKT_REQUEST_CATALOG_PAGE = 412
PKT_CATALOG_PAGE = 804
PKT_CATALOG_BUY_ITEM = 3492
PKT_PURCHASE_OK = 869
PKT_ALERT_PURCHASE_FAILED = 1404
PKT_REQUEST_CREDITS = 273
PKT_REQUEST_FRIENDS_INIT = 2781
PKT_MESSENGER_INIT = 1605
PKT_FRIENDS = 3130
PKT_GET_FRIEND_REQUESTS = 2448
PKT_LOAD_FRIEND_REQUESTS = 280
PKT_ACCEPT_FRIEND_REQUESTS = 137
PKT_DECLINE_FRIEND_REQUESTS = 2890
PKT_FRIEND_REQUEST_ERROR = 892
PKT_REQUEST_FRIEND = 3157
PKT_REMOVE_FRIENDS = 1689
PKT_SEARCH_USER = 1210
PKT_USER_SEARCH_RESULT = 973
PKT_UPDATE_FRIEND = 2800
PKT_NAVIGATOR_INIT = 2110
PKT_NAVIGATOR_INIT_REPLIES = [518, 3052, 3104, 1543, 3984, 3244]  # settings, views, lifted, collapsed, saved searches, event cats
PKT_GET_USER_FLAT_CATS = 3027
PKT_ROOM_CATEGORIES = 1562
# base_database.sql's navigator_flatcats, as scripts/load_navigator.py loads it: 9, of which 8 for members (official needs rank 7)
MEMBER_ROOM_CATEGORIES = 8
OFFICIAL_ROOM_CATEGORY = 8  # min_rank 7: a member may not create a room in it
PKT_NAVIGATOR_SEARCH = 249
PKT_NAVIGATOR_SEARCH_RESULTS = 2690
PKT_CAN_CREATE_ROOM = 2128
PKT_CAN_CREATE_ROOM_REPLY = 378
PKT_CREATE_ROOM = 2752
PKT_ROOM_CREATED = 1304
PKT_DELETE_ROOM = 532
MAXIMUM_ROOMS_USER = 50  # Arcturus's hotel.users.max.rooms
PKT_GET_GUEST_ROOM = 2230
PKT_ROOM_ENTER = 2312
PKT_FURNITURE_ALIASES = 3898
PKT_DESKTOP_VIEW = 105
PKT_ROOM_DATA = 687
PKT_ROOM_READY = 2031
PKT_ROOM_RELATIVE_MAP = 2753
PKT_ROOM_HEIGHT_MAP = 1301
PKT_ROOM_USERS = 374
PKT_HOTEL_VIEW = 122
PKT_WALK = 3320
PKT_ROOM_USER_STATUS = 1640
PKT_TALK = 1314
PKT_DANCE = 2080
PKT_SIGN = 1975
PKT_SIT = 2235
PKT_ROOM_USER_TALK = 1446
PKT_ROOM_USER_DANCE = 2233
MODEL_A_DOOR = (3, 5)  # base_database.sql's model_a: the door at (3, 5), facing east, open floor from x 4
# RoomEnter for one's own room: HideDoorbell, RoomOpen, RoomReady, the landscape, RoomOwner, rights 5, the rights list, score, event
ROOM_ENTER_OWNER = [3783, 758, 2031, 2454, 339, 780, 1284, 482, 1840]
# Then FurnitureAliases: the maps, rights again, oneself, everyone, the effect, bots, pane, thickness, RoomData, items, badges
ROOM_ENTRY_OWNER = [2753, 1301, 339, 780, 1284, 374, 1640, 374, 1640, 1167, 374, 749, 3547, 687, 1369, 1778, 2402]
PKT_USER_CREDITS = 3475
PKT_GENERIC_ALERT = 3801
PKT_MODERATOR_MESSAGE = 2030
PKT_FLOOD_CONTROL = 566  # FloodControl (the hotel's FLOOD_COUNTER)
PKT_USER_CURRENCY = 2018
SEASONAL_TYPES = [0, 1, 2, 3, 4, 5, 101, 102, 103, 104, 105]  # Arcturus's default seasonal.types
# After SecureLoginOK, UserHomeRoom and UserEffectsList, in this order. UserClothes (when the user owns clothing) and
# InventoryAchievements wait for Redis, so they can land anywhere after those three, and so can NavigatorSavedSearches, which comes
# after UserClub on a user's first login since the server started.
LOGIN_TAIL = [PKT_NEW_USER_IDENTITY, PKT_USER_PERMISSIONS, PKT_AVAILABILITY_STATUS, PKT_PING, PKT_ENABLE_NOTIFICATIONS,
              PKT_USER_ACHIEVEMENT_SCORE, PKT_IS_FIRST_LOGIN_OF_DAY, PKT_MYSTERY_BOX_KEYS, PKT_BUILDERS_CLUB_EXPIRED, PKT_CFH_TOPICS,
              PKT_FAVORITE_ROOMS_COUNT, PKT_GAME_CENTER_GAME_LIST, PKT_GAME_CENTER_ACCOUNT_INFO, PKT_GAME_CENTER_ACCOUNT_INFO,
              PKT_USER_CLUB]
LOGIN_ASYNC = (PKT_USER_CLOTHES, PKT_INVENTORY_ACHIEVEMENTS)
# base_database.sql's achievements table, as scripts/load_achievements.py loads it
ACHIEVEMENTS, ACHIEVEMENT_LEVELS = 126, 1319
INT32_MAX = 2**31 - 1


def packet(header, body=b"", length=None):
    """[int32 length of the rest][int16 header][body]"""
    return struct.pack(">iH", 2 + len(body) if length is None else length, header) + body


def pstr(s):
    b = s.encode()
    return struct.pack(">H", len(b)) + b


def header_of(f):
    return struct.unpack(">H", f[1][4:6])[0] if f is not None and f[0] == 2 and len(f[1]) >= 6 else None


def search_results(f):
    """(view, query, [(code, [(room id, name, owner name)])]) from a NewNavigatorSearchResults, read as Nitro does; None if not one."""
    if header_of(f) != PKT_NAVIGATOR_SEARCH_RESULTS:
        return None
    b, pos = f[1], 6

    def i32():
        nonlocal pos
        pos += 4
        return struct.unpack(">i", b[pos - 4:pos])[0]

    def text():
        nonlocal pos
        n = struct.unpack(">H", b[pos:pos + 2])[0]
        pos += 2 + n
        return b[pos - n:pos].decode()

    try:
        view, query, lists = text(), text(), []
        for _ in range(i32()):
            code = text()
            text(), i32()  # query, action
            pos += 1  # collapsed
            i32()  # mode
            rooms = []
            for _ in range(i32()):
                rid, name, _owner_id, owner = i32(), text(), i32(), text()
                i32(), i32(), i32(), text(), i32(), i32(), i32(), i32()  # state, users, max, description, 0, score, 0, category
                [text() for _ in range(i32())]
                i32()  # flags
                rooms.append((rid, name, owner))
            lists.append((code, rooms))
        return (view, query, lists) if pos == len(b) else None
    except (struct.error, UnicodeDecodeError):
        return None


def unit_statuses(f):
    """[(unit, x, y, z, head, body, status)] from a RoomUserStatus; None if not one."""
    if header_of(f) != PKT_ROOM_USER_STATUS:
        return None
    b, pos, out = f[1], 6, []

    def i32():
        nonlocal pos
        pos += 4
        return struct.unpack(">i", b[pos - 4:pos])[0]

    def text():
        nonlocal pos
        n = struct.unpack(">H", b[pos:pos + 2])[0]
        pos += 2 + n
        return b[pos - n:pos].decode()

    try:
        for _ in range(i32()):
            out.append((i32(), i32(), i32(), text(), i32(), i32(), text()))
        return out if pos == len(b) else None
    except (struct.error, UnicodeDecodeError):
        return None


def create_room_body(name, model="model_a", category=1, description="Made by test_poc", users_max=25, trade=0):
    return pstr(name) + pstr(description) + pstr(model) + struct.pack(">iii", category, users_max, trade)


def tail_bodies():
    """The fixed bodies of the LOGIN_TAIL packets, as Arcturus sends them: {header: [body, ...]} in order. UserPermissions,
    CfhTopics, UserClub and UserAchievementScore (which rcon progressachievement raises) are checked separately."""
    i = lambda *v: struct.pack(f">{len(v)}i", *v)
    game = lambda gid, name, bg, url: i(gid) + pstr(name) + pstr(bg) + pstr("") + pstr(url) + pstr("")
    return {
        PKT_NEW_USER_IDENTITY: [i(1)],
        PKT_AVAILABILITY_STATUS: [b"\x01\x00\x01"],  # open, not shutting down, authentic
        PKT_PING: [b""],
        PKT_ENABLE_NOTIFICATIONS: [b"\x01"],
        PKT_IS_FIRST_LOGIN_OF_DAY: [b"\x01"],
        PKT_MYSTERY_BOX_KEYS: [pstr("") + pstr("")],
        PKT_BUILDERS_CLUB_EXPIRED: [i(INT32_MAX, 0, 100, INT32_MAX)],
        PKT_FAVORITE_ROOMS_COUNT: [i(30, 0)],  # the limit, and no favourites
        PKT_GAME_CENTER_GAME_LIST: [i(2) + game(0, "snowwar", "93d4f3", "c_images/gamecenter_snowwar/")
                                    + game(3, "basejump", "68bbd2", "c_images/gamecenter_basejump/")],
        PKT_GAME_CENTER_ACCOUNT_INFO: [i(3, 100, 1), i(0, 100, 1)],
    }


def user_club(f):
    """UserClub (954) as (days left, response type, ever a member, VIP, past VIP days, minutes left, minutes since last sent), or
    None. Nitro's ClubSubscriptionInfoParser order."""
    if header_of(f) != PKT_USER_CLUB or f[1][6:18] != pstr("habbo_club") or len(f[1]) != 6 + 12 + 16 + 2 + 16:
        return None
    days, _, _, response, ever, vip, past_club, past_vip, minutes, since = struct.unpack(">4i??4i", f[1][18:])
    return (days, response, ever, vip, past_vip, minutes, since) if past_club == 0 else None


def inventory_achievements(f):
    """InventoryAchievements (2501) as {name: [(level, progress), ...]}, or None"""
    if header_of(f) != PKT_INVENTORY_ACHIEVEMENTS:
        return None
    b, pos, out = f[1], 6, {}
    try:
        (n,), pos = struct.unpack_from(">i", b, pos), pos + 4
        for _ in range(n):
            (k,), pos = struct.unpack_from(">H", b, pos), pos + 2
            name, pos = b[pos:pos + k].decode(), pos + k
            (m,), pos = struct.unpack_from(">i", b, pos), pos + 4
            out[name] = [struct.unpack_from(">ii", b, pos + 8 * j) for j in range(m)]
            pos += 8 * m
    except (struct.error, UnicodeDecodeError):
        return None
    return out if pos == len(b) else None


def achievement_list(f):
    """AchievementList (305) as ([entry, ...], default category), each entry a tuple in Nitro's AchievementData order: (id, level,
    badge, progress at level start, progress needed, reward amount, reward type, progress, final level, category, sub-category,
    level count, display method). None when f is not one."""
    if header_of(f) != PKT_ACHIEVEMENT_LIST:
        return None
    b, pos = f[1], 6

    def take(fmt):
        nonlocal pos
        v = struct.unpack_from(fmt, b, pos)[0]
        pos += struct.calcsize(fmt)
        return v

    def text():
        n = take(">H")
        return take(f">{n}s").decode()

    try:
        entries = [(take(">i"), take(">i"), text(), take(">i"), take(">i"), take(">i"), take(">i"), take(">i"), take(">?"), text(), text(),
                    take(">i"), take(">i")) for _ in range(take(">i"))]
        default = text()
    except (struct.error, UnicodeDecodeError):
        return None
    return (entries, default) if pos == len(b) else None


def user_currency(f):
    """UserCurrency (2018) as [(type, amount), ...], or None"""
    if header_of(f) != PKT_USER_CURRENCY or len(f[1]) < 10:
        return None
    n = struct.unpack(">i", f[1][6:10])[0]
    if len(f[1]) != 10 + 8 * n:
        return None
    return [struct.unpack_from(">ii", f[1], 10 + 8 * i) for i in range(n)]


def achievements_ok(f):
    """InventoryAchievements with every achievement of the database, names without ACH_"""
    a = inventory_achievements(f)
    return (a is not None and len(a) == ACHIEVEMENTS and sum(len(v) for v in a.values()) == ACHIEVEMENT_LEVELS
            and not any(n.startswith("ACH_") for n in a) and a.get("AdvancedHorticulturist", [])[:3] == [(1, 1), (2, 5), (3, 10)])


def cfh_topics(f):
    """CfhTopics (325) as [(category, [(topic, id, action), ...]), ...], or None. CfhTopicsInitMessageParser's order."""
    if header_of(f) != PKT_CFH_TOPICS:
        return None
    b, pos = f[1], 6

    def take(fmt):
        nonlocal pos
        v = struct.unpack_from(fmt, b, pos)[0]
        pos += struct.calcsize(fmt)
        return v

    def text():
        nonlocal pos
        n = take(">H")
        v = b[pos:pos + n].decode()
        pos += n
        return v

    try:
        out = []
        for _ in range(take(">i")):
            name = text()
            out.append((name, [(text(), take(">i"), text()) for _ in range(take(">i"))]))
    except struct.error:
        return None
    return out if pos == len(b) else None


def login_tail_ok(frames):
    """The LOGIN_TAIL packets among frames: fixed bodies exactly as Arcturus sends them, UserPermissions well-formed, and the 6
    call-for-help categories with 32 topics"""
    expected = tail_bodies()
    for f in frames:
        h = header_of(f)
        if h in expected:
            if not expected[h] or f != (2, packet(h, expected[h].pop(0))):
                return False
        elif h == PKT_USER_PERMISSIONS:
            if user_permissions(f) is None:
                return False
        elif h == PKT_USER_ACHIEVEMENT_SCORE:
            if len(f[1]) != 10 or struct.unpack(">i", f[1][6:])[0] < 0:
                return False
        elif h == PKT_USER_CLUB:
            club = user_club(f)
            if club is None or club[1] != 1 or not club[3]:  # response type 1 (login), VIP as Arcturus sends to everyone
                return False
        elif h == PKT_CFH_TOPICS:
            cfh = cfh_topics(f)
            if cfh is None or len(cfh) != 6 or sum(len(t) for _, t in cfh) != 32 or cfh[0][1][0] != ("cyber.sextalk", 1, "auto_ignore"):
                return False
    return all(not left for left in expected.values())


def saved_searches_ok(f):
    """The navigator's three default searches, with three ids in a row: the hotel's next ones, as Arcturus's users_saved_searches"""
    i = lambda v: struct.pack(">i", v)
    first = struct.unpack(">i", f[1][10:14])[0] if header_of(f) == PKT_NAVIGATOR_SAVED_SEARCHES and len(f[1]) >= 14 else 0
    return first > 0 and f == (2, packet(PKT_NAVIGATOR_SAVED_SEARCHES, i(3) + b"".join(
        i(first + n) + pstr(code) + pstr("") + pstr("") for n, code in enumerate(("official-root", "my", "favorites")))))


def friend_list_progress_after(h, seconds=0.5):
    """The AchievementProgress for FriendListSize a login may send last, once Redis has answered (Arcturus's
    checkFriendSizeProgress: on a user's first login, and whenever they have friends their progress has not caught up with), or
    None when none comes within seconds. Anything else that comes is put back."""
    try:
        f = h.raw(seconds)
    except TimeoutError:
        return None
    if header_of(f) == PKT_ACHIEVEMENT_PROGRESS and f[1][6:10] == struct.pack(">i", FRIEND_LIST_SIZE):
        return f
    if f is not None:
        h.unread(f)
    return None


def read_login(h):
    """The packets a login sends, as {header: frame} plus "frames", all of them in order; None when they are not all there, or out
    of order. SecureLoginOK, UserHomeRoom and UserEffectsList come first, then LOGIN_TAIL in order, with the LOGIN_ASYNC ones
    anywhere after the first three. The navigator's saved searches, which only a user's first login gets, are in it when they came
    before the last of the others: wait for them with saved_searches_after. So is FriendListSize's AchievementProgress, when it
    comes (see friend_list_progress_after)."""
    frames = []
    while len([f for f in frames if header_of(f) != PKT_NAVIGATOR_SAVED_SEARCHES]) < 3 + len(LOGIN_ASYNC) + len(LOGIN_TAIL):
        f = h.raw()
        if header_of(f) is None:
            return None
        frames.append(f)
    order = [header_of(f) for f in frames]
    rest = [x for x in order[3:] if x != PKT_NAVIGATOR_SAVED_SEARCHES]
    if order[:3] != [PKT_SECURE_LOGIN_OK, PKT_USER_HOME_ROOM, PKT_USER_EFFECTS_LIST] or \
            any(rest.count(x) != 1 for x in LOGIN_ASYNC) or [x for x in rest if x not in LOGIN_ASYNC] != LOGIN_TAIL or \
            order.count(PKT_NAVIGATOR_SAVED_SEARCHES) > 1:
        return None
    progress = friend_list_progress_after(h)
    if progress is not None:
        frames.append(progress)
        order.append(PKT_ACHIEVEMENT_PROGRESS)
    out = dict(zip(reversed(order), reversed(frames)))  # the first of each header
    out["frames"] = frames
    return out


def login_ok(lp):
    """Each login packet well-formed"""
    return (lp is not None and lp[PKT_SECURE_LOGIN_OK] == (2, packet(PKT_SECURE_LOGIN_OK)) and is_home_room(lp[PKT_USER_HOME_ROOM])
            and is_effects_list(lp[PKT_USER_EFFECTS_LIST]) and is_user_clothes(lp[PKT_USER_CLOTHES])
            and achievements_ok(lp[PKT_INVENTORY_ACHIEVEMENTS]) and login_tail_ok(lp["frames"])
            and (PKT_NAVIGATOR_SAVED_SEARCHES not in lp or saved_searches_ok(lp[PKT_NAVIGATOR_SAVED_SEARCHES])))


def saved_searches_after(h, lp):
    """The login's NavigatorSavedSearches: from lp when it came among the other login packets, else whatever arrives within 1.5 s;
    None when nothing does (not the user's first login since the server started)"""
    if PKT_NAVIGATOR_SAVED_SEARCHES in lp:
        return lp[PKT_NAVIGATOR_SAVED_SEARCHES]
    try:
        return h.raw(1.5)
    except TimeoutError:
        return None


def user_permissions(f):
    """UserPermissions (411) as (club level, security level, ambassador), or None. Nitro's UserPermissionsParser order."""
    if header_of(f) != PKT_USER_PERMISSIONS or len(f[1]) != 15:
        return None
    return struct.unpack(">ii?", f[1][6:])


def after_entry(h):
    """What follows a room's entry packets: the new-user tour's first help bubble (InClientLink), the first time a user enters a
    room of their own, then, on the next tick, a RoomUserStatus with them in it (Arcturus's refreshRightsForHabbo marks them).
    (bubble frame or None, status frame)"""
    f = h.raw()
    bubble = None
    if header_of(f) == PKT_IN_CLIENT_LINK:
        bubble, f = f, h.raw()
    return bubble, f


def user_perks(f):
    """UserPerks (2586) as [(code, requirement, allowed)], or None. Nitro's PerkAllowancesMessageParser."""
    if header_of(f) != PKT_USER_PERKS:
        return None
    b, pos, out = f[1], 6, []

    def text():
        nonlocal pos
        n = struct.unpack(">H", b[pos:pos + 2])[0]
        pos += 2 + n
        return b[pos - n:pos].decode()

    try:
        (n,), pos = struct.unpack(">i", b[pos:pos + 4]), pos + 4
        for _ in range(n):
            code, requirement = text(), text()
            (allowed,), pos = struct.unpack(">?", b[pos:pos + 1]), pos + 1
            out.append((code, requirement, allowed))
    except (struct.error, UnicodeDecodeError):
        return None
    return out if pos == len(b) else None


def hotel_login(token):
    """A /hotel connection logged in with token, and its login packets (see read_login)"""
    h = WS("/hotel")
    h.frame(2, packet(PKT_SECURE_LOGIN, pstr(token)))
    return h, read_login(h)


def user_data(f):
    """UserData (2725) as a dict, or None when f is not one. The fields of Nitro's UserInfoDataParser, in its order."""
    if header_of(f) != PKT_USER_DATA or struct.unpack(">i", f[1][:4])[0] != len(f[1]) - 4:
        return None
    b, pos, out = f[1], 6, {}
    try:
        for name, kind in (("id", "i"), ("username", "s"), ("figure", "s"), ("gender", "s"), ("motto", "s"), ("real_name", "s"),
                           ("direct_mail", "b"), ("respects_received", "i"), ("respects_remaining", "i"),
                           ("pet_respects_remaining", "i"), ("stream_publishing_allowed", "b"), ("last_access", "s"),
                           ("can_change_name", "b"), ("safety_locked", "b")):
            if kind == "i":
                (out[name],), pos = struct.unpack(">i", b[pos:pos + 4]), pos + 4
            elif kind == "b":
                (out[name],), pos = struct.unpack(">?", b[pos:pos + 1]), pos + 1
            else:
                (k,), pos = struct.unpack(">H", b[pos:pos + 2]), pos + 2
                if pos + k > len(b):
                    return None
                out[name], pos = b[pos:pos + k].decode(), pos + k
    except struct.error:
        return None
    return out if pos == len(b) else None


def is_home_room(f):
    """UserHomeRoom: [int32 home room][int32 room to enter]"""
    return f is not None and f[0] == 2 and f[1][:6] == packet(PKT_USER_HOME_ROOM, bytes(8))[:6] and len(f[1]) == 14


def effects_list(f):
    """UserEffectsList as {effect: (type, duration, inactive, seconds, permanent)}, or None when f is not one.
    [int32 count] then per effect [int32 effect][int32 type][int32 duration][int32 inactive][int32 seconds][bool permanent]"""
    if f is None or f[0] != 2 or len(f[1]) < 10:
        return None
    b = f[1]
    length, header, count = struct.unpack(">iHi", b[:10])
    if header != PKT_USER_EFFECTS_LIST or length != len(b) - 4 or count < 0 or len(b) != 10 + 21 * count:
        return None
    entries = (struct.unpack(">iiiii?", b[10 + 21 * i:31 + 21 * i]) for i in range(count))
    return {e[0]: e[1:] for e in entries}


def is_effects_list(f):
    """A well-formed UserEffectsList. Not necessarily empty: RCON tests on an earlier run may have given effects."""
    return effects_list(f) is not None


def user_clothes(f):
    """UserClothes as (set ids, names), or None when f is not one. [int32 n][int32 set id]*n [int32 m][string name]*m"""
    if f is None or f[0] != 2 or len(f[1]) < 10:
        return None
    b = f[1]
    length, header, n = struct.unpack(">iHi", b[:10])
    if header != PKT_USER_CLOTHES or length != len(b) - 4 or n < 0 or len(b) < 14 + 4 * n:
        return None
    sets = list(struct.unpack(f">{n}i", b[10:10 + 4 * n]))
    pos = 10 + 4 * n
    (m,), pos = struct.unpack(">i", b[pos:pos + 4]), pos + 4
    names = []
    for _ in range(m):
        if pos + 2 > len(b):
            return None
        (k,), pos = struct.unpack(">H", b[pos:pos + 2]), pos + 2
        names.append(b[pos:pos + k].decode())
        pos += k
    return (sets, names) if pos == len(b) else None


def is_user_clothes(f):
    """A well-formed UserClothes. Not necessarily empty: RCON tests on an earlier run may have given clothing. Clothing owned means
    the board asked Redis, so this needs Redis running and loaded (scripts/redis.sh, scripts/load_clothing.py)."""
    return user_clothes(f) is not None


class Body:
    """Reads a packet's fields in order; ok is False once a read runs past the end."""
    def __init__(self, b, pos=6):
        self.b, self.pos, self.ok = b, pos, True

    def take(self, fmt):
        n = struct.calcsize(fmt)
        if self.pos + n > len(self.b):
            self.ok = False
            return (0,) * len(fmt.lstrip(">"))
        v = struct.unpack(fmt, self.b[self.pos:self.pos + n])
        self.pos += n
        return v

    def i32(self):
        return self.take(">i")[0]

    def boolean(self):
        return self.take(">?")[0]

    def text(self):
        (k,) = self.take(">H")
        s = self.b[self.pos:self.pos + k]
        if self.pos + k > len(self.b):
            self.ok = False
        self.pos += k
        return s.decode(errors="replace")

    def done(self):
        return self.ok and self.pos == len(self.b)


def body_with(f, header):
    """f's Body when f is a binary frame of that packet, else None"""
    if f is None or f[0] != 2 or len(f[1]) < 6 or struct.unpack(">H", f[1][4:6])[0] != header:
        return None
    return Body(f[1]) if struct.unpack(">i", f[1][:4])[0] == len(f[1]) - 4 else None


def add_habbo_item(f):
    """AddHabboItem as (category, [ids]) for one category, or None"""
    b = body_with(f, PKT_ADD_HABBO_ITEM)
    if not b or b.i32() != 1:
        return None
    category, n = b.i32(), b.i32()
    ids = [b.i32() for _ in range(max(n, 0))]
    return (category, ids) if b.done() else None


def inventory_items(f):
    """InventoryItems as (total fragments, fragment, [(id, type, sprite id, extradata)]), or None. Each item as Arcturus writes an
    InteractionDefault's, or a wallpaper's, floor's, landscape's, poster's or song disk's."""
    b = body_with(f, PKT_INVENTORY_ITEMS)
    if not b:
        return None
    total, fragment, n = b.i32(), b.i32(), b.i32()
    items = []
    for _ in range(max(n, 0)):
        item_id, kind, again, sprite, category = b.i32(), b.text(), b.i32(), b.i32(), b.i32()
        flags = b.i32()  # 0 for the special categories, 256 for a limited edition
        extradata = b.text()
        if category in (1, 13) and flags & 256:
            b.i32(), b.i32()
        b.take(">????"), b.i32(), b.boolean(), b.i32()
        if kind == "S":
            b.text(), b.i32()
        if again != item_id:
            return None
        items.append((item_id, kind, sprite, extradata))
    return (total, fragment, items) if b.done() else None


def request_inventory(h):
    """Asks for the inventory, and reads its fragments: [(id, type, sprite id, extradata)], or None. Waits first, if need be, until
    half a second has passed since the connection last asked: the hotel drops it sooner (Arcturus's
    RequestInventoryItemsEvent.getRatelimit), as a real client, which asks once, never notices."""
    wait = getattr(h, "inventory_asked", 0) + 0.55 - time.monotonic()
    if wait > 0:
        time.sleep(wait)
    h.inventory_asked = time.monotonic()
    h.frame(2, packet(PKT_REQUEST_INVENTORY_ITEMS))
    items, total, seen = [], 1, 0
    while seen < total:
        inv = inventory_items(h.raw())
        if inv is None:
            return None
        total, seen = inv[0], seen + 1
        items += inv[2]
    return items


def catalog_index(f):
    """CatalogPagesList as {caption: (parent's caption, page id)}, and the mode it ends with; None when it does not read as Nitro
    reads it. A disabled page's id is -1."""
    b = body_with(f, PKT_CATALOG_PAGES_LIST)
    if not b:
        return None
    pages = {}

    def node(parent):
        visible, icon, page_id, name, caption = b.boolean(), b.i32(), b.i32(), b.text(), b.text()
        offers = [b.i32() for _ in range(max(b.i32(), 0))]
        pages[caption] = (parent, page_id)
        for _ in range(max(b.i32(), 0)):
            if not b.ok:
                return
            node(caption)

    node(None)
    if not b.ok:
        return None
    pages.pop("", None)  # the root
    has_more, mode = b.boolean(), b.text()
    return (pages, mode) if b.done() else None


def catalog_offer(b, on_page=True):
    """An offer as Nitro's CatalogPageMessageOfferData reads it: (id, name, credits, points, [(type, sprite, amount)]). on_page
    False: as PurchaseOKMessageOfferData reads it, without the [bool][str image] at the end."""
    offer_id, name, _, credits, points, _, _ = b.i32(), b.text(), b.boolean(), b.i32(), b.i32(), b.i32(), b.boolean()
    products = []
    for _ in range(max(b.i32(), 0)):
        kind = b.text()
        if kind == "b":
            products.append((kind, b.text(), 1))
            continue
        sprite, _, amount, limited = b.i32(), b.text(), b.i32(), b.boolean()
        if limited:
            b.i32(), b.i32()
        products.append((kind, sprite, amount))
    b.i32(), b.boolean()
    if on_page:
        b.boolean(), b.text()
    return (offer_id, name, credits, points, products)


def catalog_page(f):
    """CatalogPage as (page id, layout, {offer id: offer}), or None"""
    b = body_with(f, PKT_CATALOG_PAGE)
    if not b:
        return None
    page_id, mode, layout = b.i32(), b.text(), b.text()
    for _ in range(max(b.i32(), 0)):
        b.text()
    for _ in range(max(b.i32(), 0)):
        b.text()
    offers = {}
    for _ in range(max(b.i32(), 0)):
        if not b.ok:
            return None
        o = catalog_offer(b)
        offers[o[0]] = o
    b.i32(), b.boolean()
    return (page_id, layout, offers) if b.ok else None


def effects_list_add(effect, duration):
    """EffectsListAdd: [int32 effect][int32 type][int32 duration][bool permanent]"""
    return (2, packet(PKT_EFFECTS_LIST_ADD, struct.pack(">iii?", effect, 0, duration if duration > 0 else INT32_MAX, duration <= 0)))


class RconTcp:
    """The Linux server's RCON socket: tcp:HOST:PORT or unix:PATH"""

    def __init__(self, address):
        if address.startswith("unix:"):
            self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            self.s.settimeout(10)
            self.s.connect(address[5:])
        else:
            host, port = address[4:].rsplit(":", 1)
            self.s = socket.create_connection((host, int(port)), timeout=10)
        self.fd = self.s.fileno()
        self.buf = b""

    def write(self, data):
        self.s.sendall(data)

    def readline(self, deadline):
        while b"\n" not in self.buf:
            left = deadline - time.time()
            if left <= 0 or not select.select([self.fd], [], [], left)[0]:
                return None
            chunk = self.s.recv(4096)
            if not chunk:
                return None
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return line.rstrip(b"\r").decode(errors="replace")

    def close(self):
        self.s.close()


class Rcon:
    """The board's serial port, raw 8N1 at 115200. Opening the port sets DTR and RTS together, which does not reset the board, and
    with HUPCL off closing it leaves them alone."""

    def __init__(self, port):
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        a = termios.tcgetattr(self.fd)
        a[0] = a[1] = a[3] = 0  # no input, output or line processing
        a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        a[4] = a[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSANOW, a)
        termios.tcflush(self.fd, termios.TCIFLUSH)
        self.buf = b""

    def write(self, data):
        os.write(self.fd, data)

    def readline(self, deadline):
        """The next line without its line ending, or None at the deadline"""
        while b"\n" not in self.buf:
            left = deadline - time.time()
            if left <= 0 or not select.select([self.fd], [], [], left)[0]:
                return None
            self.buf += os.read(self.fd, 4096)
        line, self.buf = self.buf.split(b"\n", 1)
        return line.rstrip(b"\r").decode(errors="replace")

    def close(self):
        os.close(self.fd)


def rcon_raw(s, line, timeout=5):
    """Sends one line; the reply, skipping log lines, or None"""
    s.write(line + b"\n")
    deadline = time.time() + timeout
    s.skipped = []  # the other lines read meanwhile, shown when a check fails
    while (got := s.readline(deadline)) is not None:
        s.skipped.append(got)
        # Usually the whole line. But Wi-Fi driver messages are printed by the ROM, past the lock that keeps printf lines whole, so
        # a reply can land after part of one. And on the computer this was written on, the serial port sometimes delivers stale bytes
        # over and over (a USB-serial problem on that host, seen a few seconds after flashing), mangling the start of the line into
        # "dCON {" or "RRRRCCCCON {". The JSON after it has always been intact.
        at = got.find("CON {")
        if at >= 0:
            try:
                return json.loads(got[at + 4:])
            except ValueError:
                pass  # split by another message: keep looking until the deadline
    return None


def rcon(s, key, data):
    return rcon_raw(s, json.dumps({"key": key, "data": data}).encode())


def nothing_arrives(w, seconds):
    """True when the connection stays open and silent"""
    try:
        w.raw(seconds)
        return False
    except TimeoutError:
        return True


def authed_ws(token):
    w = WS()
    w.send({"type": "auth", "token": token})
    return w, w.recv()


status, body, _ = api("GET", "/api/health")
check("health endpoint answers", status == 200 and body.get("status") == "ok", body)
check("test page is served", api("GET", "/")[0] == 200)
status, _, _ = api("GET", "/missing")
check("unknown path gives 404", status == 404, status)
status, body, _ = api("POST", "/api/login", {"username": USER})
check("login without a password gives 400", status == 400, status)

status, body, _ = api("POST", "/api/login", {"username": USER, "password": "wrong-password"})
check("wrong password gives 401", status == 401 and "token" not in body, status)
status, body, resp = api("POST", "/api/login", {"username": USER, "password": PASSWORD})
check("login is locked right after a failure (429)", status == 429 and resp.getheader("Retry-After") is not None, status)
time.sleep(1.2)

status, body, _ = api("POST", "/api/login", {"username": USER, "password": PASSWORD})
token = body.get("token", "")
check("correct login returns a 64-hex token", status == 200 and re.fullmatch(r"[0-9a-f]{64}", token) is not None, status)
check("each login gets a different token", login(30) != token)
check("session rejected without a token", api("GET", "/api/session")[0] == 401)
check("session rejected with a made-up token", api("GET", "/api/session", token="0" * 64)[0] == 401)
status, body, _ = api("GET", "/api/session", token=token)
check("session accepted with the token", status == 200 and body.get("user") == USER and 0 < body.get("expires_in", 0) <= 900, body)

# Registration. Accounts last until the server restarts, so a later run finds this one taken: the same name and password each run.
REG_USER = "PocTester"
REG_PASSWORD = hashlib.sha256((PASSWORD + REG_USER).encode()).hexdigest()[:24]
status, body, _ = api("POST", "/api/register", {"username": REG_USER, "password": REG_PASSWORD, "ttl_s": 30})
check("register a new account: 201 with a token (or 409 when an earlier run since the restart made it)",
      (status == 201 and re.fullmatch(r"[0-9a-f]{64}", body.get("token", "")) is not None) or status == 409, status)
if status == 201:
    api("POST", "/api/logout", token=body["token"])
status, body, _ = api("POST", "/api/register", {"username": REG_USER.swapcase(), "password": "another password"})
check("registering a taken name, in any case, gives 409 username_taken", status == 409 and body == {"error": "username_taken"},
      (status, body))
for name, data, error in (("a name of 2 characters", {"username": "ab", "password": "long enough"}, "invalid_username"),
                          ("a name of 16 characters", {"username": "a" * 16, "password": "long enough"}, "invalid_username"),
                          ("a space in the name", {"username": "two words", "password": "long enough"}, "invalid_username"),
                          ("a password of 7 characters", {"username": "Fine-Name", "password": "1234567"}, "invalid_password"),
                          ("a password of 65 characters", {"username": "Fine-Name", "password": "p" * 65}, "invalid_password")):
    status, body, _ = api("POST", "/api/register", data)
    check(f"registering with {name} gives 400 {error}", status == 400 and body == {"error": error}, (status, body))
status, body, _ = api("POST", "/api/register", {"username": "Fine-Name"})
check("registering without a password gives 400", status == 400, status)
status, body, _ = api("POST", "/api/login", {"username": REG_USER.lower(), "password": REG_PASSWORD, "ttl_s": 30})
reg_token = body.get("token", "")
check("the registered account logs in, typed in any case (and failed registrations did not lock logins)", status == 200, status)
status, body, _ = api("GET", "/api/session", token=reg_token)
check("  as the account is spelt", status == 200 and body.get("user") == REG_USER, body)
h, _ = hotel_login(reg_token)
h.frame(2, packet(PKT_USER_DATA_REQUEST))
ud = None
while ud is None and (f := h.raw()) is not None:
    ud = user_data(f)
check("  and enters the hotel as that user", ud is not None and ud["username"] == REG_USER, ud)
h.close()
api("POST", "/api/logout", token=reg_token)
status, _, _ = api("POST", "/api/login", {"username": REG_USER, "password": REG_PASSWORD + "x"})
check("the registered account refuses a wrong password", status == 401, status)
time.sleep(1.2)  # the lockout after that failure

w = WS()
check("websocket handshake", w.ok)
w.send({"type": "echo", "data": "hi"})
m = w.recv()
check("websocket message before auth is refused", m == {"type": "error", "error": "auth_required"}, m)
check("  and the connection is closed", w.closed())
w, m = authed_ws("f" * 64)
check("websocket with a bad token is refused", m == {"type": "error", "error": "auth_required"}, m)
check("  and the connection is closed", w.closed())
w = WS()
t0 = time.time()
m = w.recv(10)
check("silent websocket times out", m == {"type": "error", "error": "auth_timeout"} and 3.5 < time.time() - t0 < 7.5, m)
w.close()

a, m = authed_ws(token)
check("websocket auth succeeds", m and m.get("type") == "auth_ok" and m.get("user") == USER, m)
a.send({"type": "echo", "data": "hello <é> \"quoted\""})
m = a.recv()
check("echo round trip", m == {"type": "echo", "data": "hello <é> \"quoted\""}, m)
b, m = authed_ws(token)
check("second client authenticates", m and m.get("type") == "auth_ok", m)
a.send({"type": "broadcast", "data": "to all"})
ma, mb = a.recv(), b.recv()
check("broadcast reaches both clients", all(x and x.get("type") == "broadcast" and x.get("data") == "to all" for x in (ma, mb)), (ma, mb))
a.send({"type": "nope"})
check("unknown message gets an error", a.recv() == {"type": "error", "error": "unknown_message"})
m = a.recv(8, skip_ticks=False)
check("server pushes a tick", m and m.get("type") == "tick" and m.get("clients") == 2, m)

status, _, _ = api("POST", "/api/logout", token=token)
check("logout succeeds", status == 200, status)
for name, w in (("first", a), ("second", b)):
    m = w.recv()
    check(f"logout ends the {name} websocket", m == {"type": "session_ended", "reason": "logout"}, m)
    check("  and the connection is closed", w.closed())
check("token is dead after logout", api("GET", "/api/session", token=token)[0] == 401)
check("logout again gives 401", api("POST", "/api/logout", token=token)[0] == 401)

big_token = login(60)
w, _ = authed_ws(big_token)
w.frame(1, b"x" * 600)
m = w.recv()
check("oversized frame is refused", m == {"type": "error", "error": "unsupported_frame"}, m)
check("  and the connection is closed", w.closed())
w, _ = authed_ws(big_token)
w.frame(2, b"\x00\x01")
check("binary frame is refused", w.recv() == {"type": "error", "error": "unsupported_frame"})
w.close()
ok = 0
for _ in range(20):
    w, m = authed_ws(big_token)
    ok += bool(m and m.get("type") == "auth_ok")
    w.close()
    time.sleep(0.15)
check("20 connect/disconnect cycles all work", ok == 20, ok)
api("POST", "/api/logout", token=big_token)

# /hotel: binary packets, independent of the /ws clients
ht = login(60)
h = WS("/hotel")
check("hotel handshake", h.ok)
h.frame(2, packet(PKT_SECURE_LOGIN, pstr(ht)))
f = h.raw()
check("hotel login gets SecureLoginOK", f == (2, packet(PKT_SECURE_LOGIN_OK)), f)
f = h.raw()
check("  then UserHomeRoom with its two int32s", is_home_room(f), f)
f = h.raw()
check("  then UserEffectsList", is_effects_list(f), f)
rest = []
while len([f for f in rest if header_of(f) != PKT_NAVIGATOR_SAVED_SEARCHES]) < len(LOGIN_ASYNC) + len(LOGIN_TAIL):
    rest.append(h.raw())
    if header_of(rest[-1]) is None:
        break
by_header = {}
for f in rest:
    by_header.setdefault(header_of(f), f)
check(f"  then the {len(LOGIN_TAIL)} packets from NewUserIdentity to UserClub in order, with UserClothes and InventoryAchievements "
      "among them", [header_of(f) for f in rest if header_of(f) not in LOGIN_ASYNC + (PKT_NAVIGATOR_SAVED_SEARCHES,)] == LOGIN_TAIL
      and is_user_clothes(by_header.get(PKT_USER_CLOTHES)), [header_of(f) for f in rest])
check("  each with Arcturus's body, as Nitro parses it", login_tail_ok(rest), rest)
check(f"  InventoryAchievements from Redis: {ACHIEVEMENTS} achievements, {ACHIEVEMENT_LEVELS} levels (scripts/load_achievements.py)",
      achievements_ok(by_header.get(PKT_INVENTORY_ACHIEVEMENTS)), inventory_achievements(by_header.get(PKT_INVENTORY_ACHIEVEMENTS)))
club = user_club(by_header.get(PKT_USER_CLUB))
check("  UserClub at login: response type 1, VIP, minutes left matching days left", club is not None and club[1] == 1 and club[3]
      and (club[0] == 0) == (club[5] == 0), club)
perms = user_permissions(by_header.get(PKT_USER_PERMISSIONS))
check("  UserPermissions: no club, a Member (security level 1), not an ambassador", perms == (0, 1, False), perms)
cfh = cfh_topics(by_header.get(PKT_CFH_TOPICS))
check("  CfhTopics: the 6 categories of base_database.sql, 32 topics",
      cfh is not None and [c for c, _ in cfh] == ["cyber", "scamming", "badwords", "badbehavior", "account", "hacking"]
      and sum(len(t) for _, t in cfh) == 32, cfh)
f = saved_searches_after(h, {k: v for k, v in by_header.items() if k == PKT_NAVIGATOR_SAVED_SEARCHES})
if f is not None:  # only on the user's first login
    check("  and NavigatorSavedSearches: the three defaults, with the hotel's next ids (the user's first login)",
          saved_searches_ok(f), f)
f = friend_list_progress_after(h)
if f is not None:  # on the user's first login: started at 1, though they have no friends, as Arcturus
    check("  and AchievementProgress for FriendListSize (the user's first login)", f is not None, f)
h.frame(2, packet(PKT_REQUEST_ACHIEVEMENTS))
al = achievement_list(h.raw())
entries = {e[0]: e for e in al[0]} if al else {}
# The rcon checks below progress AdvancedHorticulturist (981), so on a second run against the same server it has been started.
# FriendListSize was started by the login.
check(f"RequestAchievements gets AchievementList: {ACHIEVEMENTS} achievements, none started (but 981 and FriendListSize), each "
      "working on its level 1",
      al is not None and len(al[0]) == ACHIEVEMENTS and al[1] == "" and len(entries) == ACHIEVEMENTS
      and all(e[1] == 1 and e[2].endswith("1") and e[3] == 0 and e[4] > 0 and e[7] == 0 and not e[8] and e[12] == 0
              for e in al[0] if e[0] not in (981, FRIEND_LIST_SIZE))
      and sum(e[11] for e in al[0]) == ACHIEVEMENT_LEVELS,
      al and [e for e in al[0] if e[0] not in (981, FRIEND_LIST_SIZE) and (e[1] != 1 or e[7] or e[8])][:3])
fl = entries.get(FRIEND_LIST_SIZE)
check("  and FriendListSize at progress 1, short of its level 1", fl is not None and fl[1] == 1 and fl[7] == 1 and not fl[8], fl)
# base_database.sql: AdvancedHorticulturist is ids 981-990, games, 10 levels; level 1 needs 1 and rewards 10 of currency 0
e = entries.get(981)
check("  with each achievement's id, category, rewards and level count from the database",
      e == (981, 1, "ACH_AdvancedHorticulturist1", 0, 1, 10, 0, 0, False, "games", "", 10, 0)
      or (e is not None and e[7] > 0 and e[2] == f"ACH_AdvancedHorticulturist{e[1]}" and e[9:12] == ("games", "", 10)), e)
h.frame(2, packet(PKT_REQUEST_CREDITS))
f, f2 = h.raw(), h.raw()
check("RequestCredits gets UserCredits, the balance as \"N.0\" (a new user has 2500)",
      header_of(f) == PKT_USER_CREDITS and re.fullmatch(r"\d+\.0", f[1][8:].decode(errors="replace")) is not None
      and f[1][6:8] == struct.pack(">H", len(f[1]) - 8), f)
cur = user_currency(f2)
check(f"  then UserCurrency: the {len(SEASONAL_TYPES)} seasonal types in order, none negative",
      cur is not None and [t for t, _ in cur] == SEASONAL_TYPES and all(a >= 0 for _, a in cur), (f2, cur))
h.frame(2, packet(PKT_REQUEST_FRIENDS_INIT))
f, f2 = h.raw(), h.raw()
check("RequestInitFriends gets MessengerInit: limits 300 and 1100, the base data's (the API user is a member), no categories",
      header_of(f) == PKT_MESSENGER_INIT and f[1][6:] == struct.pack(">iiii", 300, 1337, 1100, 0), f)
check("  then Friends: no friends, 0 pages", header_of(f2) == PKT_FRIENDS and f2[1][6:] == struct.pack(">iii", 0, 0, 0), f2)
h.frame(2, packet(PKT_GET_FRIEND_REQUESTS))
f = h.raw()
check("GetFriendRequests gets LoadFriendRequests: none", header_of(f) == PKT_LOAD_FRIEND_REQUESTS and f[1][6:] == struct.pack(">ii", 0, 0), f)
h.frame(2, packet(PKT_DECLINE_FRIEND_REQUESTS, b"\x01"))
check("DeclineFriendRequests (all) with none is answered by nothing", nothing_arrives(h, 1))
h.frame(2, packet(PKT_ACCEPT_FRIEND_REQUESTS, struct.pack(">ii", 1, 99999999)))
f = h.raw()
check("AcceptFriendRequests from a user who does not exist gets FriendRequestError 4",
      header_of(f) == PKT_FRIEND_REQUEST_ERROR and f[1][6:] == struct.pack(">ii", 0, 4), f)
h.frame(2, packet(PKT_REQUEST_FRIEND, pstr("nobody-" + os.urandom(4).hex())))
f = h.raw()
check("RequestFriend to a name nobody has gets FriendRequestError 4",
      header_of(f) == PKT_FRIEND_REQUEST_ERROR and f[1][6:] == struct.pack(">ii", 0, 4), f)
h.frame(2, packet(PKT_REMOVE_FRIENDS, struct.pack(">ii", 1, 99999999)))
f = h.raw()
check("RemoveFriends answers with UpdateFriend removing each id sent",
      header_of(f) == PKT_UPDATE_FRIEND and f[1][6:] == struct.pack(">iiii", 0, 1, -1, 99999999), f)
h.frame(2, packet(PKT_SEARCH_USER, pstr(" " + USER.upper() + " ")))
f = h.raw()
body = f[1][6:] if header_of(f) == PKT_USER_SEARCH_RESULT else b""
own = struct.pack(">H", len(USER.encode())) + USER.encode()
check("SearchUser for one's own name, spaced and upper case: no friends, oneself among the others",
      body[:4] == struct.pack(">i", 0) and own in body, f)
h.frame(2, packet(PKT_NAVIGATOR_INIT))
got = [header_of(h.raw()) for _ in PKT_NAVIGATOR_INIT_REPLIES]
check("NewNavigatorInit gets settings, views, lifted rooms, collapsed lists, saved searches and event categories",
      got == PKT_NAVIGATOR_INIT_REPLIES, got)
h.frame(2, packet(PKT_GET_USER_FLAT_CATS))
f = h.raw()
count = struct.unpack(">i", f[1][6:10])[0] if header_of(f) == PKT_ROOM_CATEGORIES and len(f[1]) >= 10 else None
check(f"GetUserFlatCats gets RoomCategories from Redis: the {MEMBER_ROOM_CATEGORIES} a member may see", count == MEMBER_ROOM_CATEGORIES,
      (count, f))
h.frame(2, packet(PKT_CAN_CREATE_ROOM))
f = h.raw()
owned = struct.unpack(">ii", f[1][6:14]) if header_of(f) == PKT_CAN_CREATE_ROOM_REPLY and len(f[1]) == 14 else None
check(f"RequestCanCreateRoom gets CanCreateRoom: may create, at most {MAXIMUM_ROOMS_USER}", owned == (0, MAXIMUM_ROOMS_USER), f)
room_name = "poc " + os.urandom(4).hex()
# Each wrong one is dropped without an answer, as Arcturus does, so CanCreateRoom is the next packet after them.
for why, body in [("a model that does not exist", create_room_body(room_name, model="model_nope")),
                  ("a category above the user's rank", create_room_body(room_name, category=OFFICIAL_ROOM_CATEGORY)),
                  ("a category that does not exist", create_room_body(room_name, category=99999)),
                  ("a name under 3 characters, trimmed", create_room_body("  ab  ")),
                  ("over 250 users", create_room_body(room_name, users_max=251))]:
    h.frame(2, packet(PKT_CREATE_ROOM, body))
    h.frame(2, packet(PKT_CAN_CREATE_ROOM))
    f = h.raw()
    check(f"RequestCreateRoom with {why} creates nothing", header_of(f) == PKT_CAN_CREATE_ROOM_REPLY, f)
h.frame(2, packet(PKT_CREATE_ROOM, create_room_body(room_name)))
f = h.raw()
room_id = struct.unpack(">i", f[1][6:10])[0] if header_of(f) == PKT_ROOM_CREATED and len(f[1]) >= 10 else None
check("RequestCreateRoom with a model and category from Redis gets RoomCreated with its id and name",
      room_id is not None and f[1][10:] == pstr(room_name), f)
h.frame(2, packet(PKT_NAVIGATOR_SEARCH, pstr("myworld_view") + pstr("")))
res = search_results(h.raw())
check("NavigatorSearch myworld_view lists it in my rooms",
      res is not None and res[0] == "myworld_view" and res[2][:1] and res[2][0][0] == "my"
      and (room_id, room_name, USER) in res[2][0][1], res)
h.frame(2, packet(PKT_NAVIGATOR_SEARCH, pstr("hotel_view") + pstr("roomname:" + room_name.upper())))
res = search_results(h.raw())
check("  and a roomname: search finds it, in one query list",
      res is not None and [code for code, _ in res[2]] == ["query"] and res[2][0][1] == [(room_id, room_name, USER)], res)
h.frame(2, packet(PKT_NAVIGATOR_SEARCH, pstr("hotel_view") + pstr("")))
res = search_results(h.raw())
check("NavigatorSearch hotel_view: popular, then its category with \"more\"",
      res is not None and [code for code, _ in res[2]][:1] == ["popular"]
      and any((room_id, room_name, USER) in rooms for _, rooms in res[2][1:]), res)
h.frame(2, packet(PKT_GET_GUEST_ROOM, struct.pack(">iii", room_id or 0, 1, 0)))
f = h.raw()
check("GetGuestRoom gets RoomData for it, telling the client to enter",
      header_of(f) == PKT_ROOM_DATA and f[1][6:7] == b"\x01" and f[1][7:11] == struct.pack(">i", room_id or 0), f)
h.frame(2, packet(PKT_ROOM_ENTER, struct.pack(">i", room_id or 0) + pstr("")))
frames = [h.raw() for _ in ROOM_ENTER_OWNER]
check("RoomEnter for one's own room: doorbell hidden, open, ready, landscape, owner rights, score, event",
      [header_of(f) for f in frames] == ROOM_ENTER_OWNER, [header_of(f) for f in frames])
ready = next((f for f in frames if header_of(f) == PKT_ROOM_READY), None)
check("  RoomReady names the model, fetched from Redis", ready is not None and ready[1][6:] == pstr("model_a") +
      struct.pack(">i", room_id or 0), ready)
h.frame(2, packet(PKT_FURNITURE_ALIASES))
frames = [h.raw() for _ in ROOM_ENTRY_OWNER]
check("FurnitureAliases enters it: maps, rights, users, the room's data and items",
      [header_of(f) for f in frames] == ROOM_ENTRY_OWNER, [header_of(f) for f in frames])
rel = next((f for f in frames if header_of(f) == PKT_ROOM_RELATIVE_MAP), None)
hm = next((f for f in frames if header_of(f) == PKT_ROOM_HEIGHT_MAP), None)
rows = hm[1][13:].decode().split("\r") if hm is not None and len(hm[1]) > 13 else []
width, tiles = struct.unpack(">ii", rel[1][6:14]) if rel is not None and len(rel[1]) >= 14 else (None, None)
check("  the heightmap and the relative map agree on the room's size",
      rows and width == len(rows[0]) and tiles == width * len(rows) and len(rel[1]) == 14 + 2 * tiles, (width, tiles, rows[:2]))
users = next((f for f in frames if header_of(f) == PKT_ROOM_USERS), None)
check("  and the user is in it", users is not None and users[1][6:10] == struct.pack(">i", 1) and
      struct.pack(">H", len(USER.encode())) + USER.encode() in users[1], users)
bubble, f = after_entry(h)
if bubble is not None:  # the first time in a room of one's own (the user's nux is saved: not on a second run)
    check("  the first time in one's own room: the new-user tour's first help bubble (InClientLink)",
          bubble == (2, packet(PKT_IN_CLIENT_LINK, pstr(NUX_FIRST_BUBBLE))), bubble)
check("  then, on the next tick, the user's status", unit_statuses(f) == [(0, *MODEL_A_DOOR, "0.0", 2, 2, "/flatctrl 5/")], f)
h.frame(2, packet(PKT_NAVIGATOR_SEARCH, pstr("hotel_view") + pstr("")))
res = search_results(h.raw())
check("  with someone in it, the room is popular", res is not None and res[2] and res[2][0][0] == "popular"
      and (room_id, room_name, USER) in res[2][0][1], res)
h.frame(2, packet(PKT_DESKTOP_VIEW))
f = h.raw()
check("DesktopView leaves the room: HotelView", header_of(f) == PKT_HOTEL_VIEW, f)
h.frame(2, packet(PKT_ROOM_ENTER, struct.pack(">i", room_id or 0) + pstr("")))
[h.raw() for _ in ROOM_ENTER_OWNER]
h.frame(2, packet(PKT_FURNITURE_ALIASES))
[h.raw() for _ in ROOM_ENTRY_OWNER]
after_entry(h)
# The room stays loaded while its owner is online, so, as Arcturus's unit counter, the second entry is unit 1 and the third unit 2.
unit = 1
dx, dy = MODEL_A_DOOR
h.frame(2, packet(PKT_WALK, struct.pack(">ii", dx + 2, dy)))
steps = [unit_statuses(h.raw()) for _ in range(3)]
check("Walk two tiles east of the door: one step a tick, each from the tile left, then standing",
      steps == [[(unit, dx, dy, "0.0", 2, 2, f"/flatctrl 5/mv {dx + 1},{dy},0.0/")],
                [(unit, dx + 1, dy, "0.0", 2, 2, f"/flatctrl 5/mv {dx + 2},{dy},0.0/")],
                [(unit, dx + 2, dy, "0.0", 2, 2, "/flatctrl 5/")]], steps)
h.frame(2, packet(PKT_WALK, struct.pack(">ii", dx, dy)))
frames = [h.raw() for _ in range(3)]
check("Walking back onto the door: two steps west, then out of the room to the hotel view",
      [header_of(f) for f in frames] == [PKT_ROOM_USER_STATUS, PKT_ROOM_USER_STATUS, PKT_HOTEL_VIEW]
      and unit_statuses(frames[1]) == [(unit, dx + 1, dy, "0.0", 6, 6, f"/flatctrl 5/mv {dx},{dy},0.0/")], frames)


def body_of(f):
    return f[1][6:] if f else b""


def frames_until(header, limit=6):
    """Frames up to and including the first with this header (the rank's name prefix may come around chat)."""
    got = []
    for _ in range(limit):
        got.append(h.raw())
        if got[-1] is None or header_of(got[-1]) == header:
            break
    return got


h.frame(2, packet(PKT_ROOM_ENTER, struct.pack(">i", room_id or 0) + pstr("")))
[h.raw() for _ in ROOM_ENTER_OWNER]
h.frame(2, packet(PKT_FURNITURE_ALIASES))
[h.raw() for _ in ROOM_ENTRY_OWNER]
after_entry(h)
unit = 2
h.frame(2, packet(PKT_TALK, pstr("hello :)") + struct.pack(">i", 0)))
frames = frames_until(PKT_ROOM_USER_TALK)
check("Talk comes back: the user's unit, the message, a smile, the normal bubble, its length",
      body_of(frames[-1]) == struct.pack(">i", unit) + pstr("hello :)") + struct.pack(">iiii", 1, 0, 0, 8), frames)
h.frame(2, packet(PKT_DANCE, struct.pack(">i", 1)))
frames = frames_until(PKT_ROOM_USER_DANCE)
check("Dance: RoomUserDance to the room", body_of(frames[-1]) == struct.pack(">ii", unit, 1), frames)
h.frame(2, packet(PKT_SIGN, struct.pack(">i", 7)))
frames = frames_until(PKT_ROOM_USER_STATUS)
st = unit_statuses(frames[-1])
check("Sign: shown in a status on the next tick", st is not None and len(st) == 1 and st[0][6].endswith("/sign 7/"), frames)
h.frame(2, packet(PKT_SIT))
frames = frames_until(PKT_ROOM_USER_STATUS)
st = unit_statuses(frames[-1])
check("Sit: a status with sit 0.5 at once, the dance stopped first",
      PKT_ROOM_USER_DANCE in [header_of(f) for f in frames] and st is not None and "/sit 0.5/" in st[0][6], frames)
h.frame(2, packet(PKT_DESKTOP_VIEW))
frames_until(PKT_HOTEL_VIEW)
h.frame(2, packet(PKT_DELETE_ROOM, struct.pack(">i", room_id or 0)))
f = h.raw()
check("  its owner's furniture back in their inventory, told even of none (Arcturus's ejectUserFurni): AddHabboItem, no items",
      f is not None and header_of(f) == PKT_ADD_HABBO_ITEM and body_of(f) == struct.pack(">iii", 1, 1, 0), f)
h.frame(2, packet(PKT_NAVIGATOR_SEARCH, pstr("hotel_view") + pstr("roomname:" + room_name)))
res = search_results(h.raw())
check("RequestDeleteRoom deletes it: the search finds nothing", res is not None and res[2] == [("query", [])], res)
h.frame(2, packet(PKT_USER_DATA_REQUEST))
f = h.raw()
ud = user_data(f)
check("UserData request gets UserData (2725), parsed as Nitro does", ud is not None, f)
check("  with the user's name, figure and gender, and the defaults",
      ud is not None and ud["id"] > 0 and ud["username"] == USER and ud["real_name"] == USER and ud["figure"] != ""
      and ud["gender"] in ("M", "F") and ud["respects_remaining"] == 3 and ud["pet_respects_remaining"] == 3
      and ud["last_access"] == "01-01-1970 00:00:00" and not ud["can_change_name"] and not ud["safety_locked"], ud)
f = h.raw()
perks = user_perks(f)
check("  then UserPerks: Arcturus's 15, a member allowed all but the ones a permission gives",
      perks is not None and len(perks) == 15 and perks[6] == ("TRADE", "requirement.unfulfilled.no_trade_lock", True)
      and {c for c, _, allowed in perks if not allowed} == {"USE_GUIDE_TOOL", "GIVE_GUIDE_TOURS", "JUDGE_CHAT_REVIEWS",
                                                             "HEIGHTMAP_EDITOR_BETA", "CAMERA"}, (f, perks))
f = h.raw()
check("  then MeMenuSettings: users_settings' defaults",
      f == (2, packet(PKT_ME_MENU_SETTINGS, struct.pack(">iii???ii", 100, 100, 100, False, False, False, 1, 0))), f)
h.frame(2, packet(PKT_USER_DATA_REQUEST))
ud2 = user_data(h.raw())
h.raw(), h.raw()  # its UserPerks and MeMenuSettings
check("  asked again, the same user id", ud2 is not None and ud is not None and ud2["id"] == ud["id"], (ud, ud2))
w, m = authed_ws(ht)
check("same token also works on /ws", m and m.get("type") == "auth_ok", m)
w.send({"type": "broadcast", "data": "json only"})
check("/ws broadcast reaches /ws", (w.recv() or {}).get("type") == "broadcast")
m = w.recv(8, skip_ticks=False)
check("/ws tick counts only /ws clients", m and m.get("type") == "tick" and m.get("clients") == 1, m)
check("hotel gets no ticks or broadcasts", nothing_arrives(h, 1))
h.frame(2, packet(9999, b"\x01\x02"))
check("unknown hotel packet is ignored, connection stays open", nothing_arrives(h, 1.5))
h2, lp = hotel_login(ht)
check("second hotel login for the same user succeeds", login_ok(lp), lp)
check("  and closes the first one", h.raw() is None)
check("  while the new one stays open", nothing_arrives(h2, 1.5))
h3, lp = hotel_login(ht)
check("a third login replaces the second", login_ok(lp) and h2.raw() is None, lp)
api("POST", "/api/logout", token=ht)
check("logout closes the /ws client", (w.recv() or {}).get("type") == "session_ended" and w.closed())
check("logout closes the hotel client without a message", h3.raw() is None)

h = WS("/hotel")
h.frame(2, packet(PKT_SECURE_LOGIN, pstr("f" * 64)))
f = h.raw()
check("hotel login with a bad ticket is closed", f is None, f)
ht = login(60)
for name, data in (("wrong length prefix", packet(PKT_SECURE_LOGIN, pstr(ht), length=99)),
                   ("truncated ticket", packet(PKT_SECURE_LOGIN, struct.pack(">H", 64) + b"ab")),
                   ("packet shorter than a header", b"\x00\x00")):
    h = WS("/hotel")
    h.frame(2, data)
    f = h.raw()
    check(f"hotel {name} is closed", f is None, f)
hp = WS("/hotel")
hp.frame(2, packet(PKT_USER_DATA_REQUEST))
check("UserData request before login is ignored", nothing_arrives(hp, 1))
hp.frame(2, packet(PKT_SECURE_LOGIN, pstr(ht)))
check("  and login still works after it", login_ok(read_login(hp)))
hp.close()
h = WS("/hotel")
h.send({"type": "auth", "token": ht})
f = h.raw()
check("hotel text frame is closed without JSON", f is None, f)
h = WS("/hotel")
t0 = time.time()
f = h.raw(10)
check("silent hotel client is closed after ~5 s, without JSON", f is None and 3.5 < time.time() - t0 < 7.5, (f, time.time() - t0))
api("POST", "/api/logout", token=ht)

short = login(5)
w, m = authed_ws(short)
check("short session opens", m and m.get("type") == "auth_ok" and m.get("expires_in") <= 5, m)
m = w.recv(10)
check("expiry ends the websocket", m == {"type": "session_ended", "reason": "expired"}, m)
check("  and the connection is closed", w.closed())
check("expired token is rejected", api("GET", "/api/session", token=short)[0] == 401)

if len(sys.argv) > 2:  # RCON on the serial port, or on a socket
    RCON_SECRET = os.environ.get("HOTEL_RCON_SECRET", "")
    on_socket = sys.argv[2].startswith(("tcp:", "unix:"))
    if on_socket and RCON_SECRET:
        for name, line in (("a wrong secret", json.dumps({"key": "auth", "data": {"secret": RCON_SECRET + "x"}})),
                           ("no secret", json.dumps({"key": "giveeffect", "data": {"username": USER, "effect_id": 7}}))):
            s = RconTcp(sys.argv[2])
            r = rcon_raw(s, line.encode())
            check(f"rcon with {name} is refused, and the connection closed",
                  r == {"status": 1, "message": "not authenticated"} and s.readline(time.time() + 2) is None, r)
            s.close()
    s = RconTcp(sys.argv[2]) if on_socket else Rcon(sys.argv[2])
    if on_socket and RCON_SECRET:
        r = rcon(s, "auth", {"secret": RCON_SECRET})
        check("rcon: the secret is accepted", r == {"status": 0, "message": "authenticated"}, r)
    if sys.argv[2].startswith("unix:"):
        check("rcon: the Unix socket is this user's alone (0600)", os.stat(sys.argv[2][5:]).st_mode & 0o777 == 0o600,
              oct(os.stat(sys.argv[2][5:]).st_mode))
    ht = login(60)
    h, lp = hotel_login(ht)
    check("rcon: hotel login", login_ok(lp), lp)
    r = rcon(s, "giveeffect", {"username": USER, "effect_id": 7, "duration": 3600})
    check("rcon giveeffect succeeds", r == {"status": 0, "message": ""}, (r, s.skipped[-6:]))
    f = h.raw()
    check("  and the client gets EffectsListAdd", f == effects_list_add(7, 3600), f)
    r = rcon(s, "giveeffect", {"username": USER, "effect_id": 8, "duration": 0})
    f = h.raw()
    check("rcon giveeffect with duration 0 is permanent", r == {"status": 0, "message": ""} and f == effects_list_add(8, 0), (r, f))
    # catalog_clothing 1 is clothing_squid, figure set 3356, in base_database.sql
    r = rcon(s, "giveclothing", {"username": USER, "clothing_id": 1})
    if r == {"status": 0, "message": ""}:  # first run since the board booted
        clothes = user_clothes(h.raw())
        check("rcon giveclothing sends UserClothes with its definition from Redis",
              clothes is not None and 3356 in clothes[0] and "clothing_squid" in clothes[1], clothes)
    else:
        check("rcon giveclothing succeeds (or the user has it from an earlier run)", r == {"status": 1, "message": "already owned"}, r)
    r = rcon(s, "giveclothing", {"username": USER, "clothing_id": 1})
    check("rcon giveclothing again gives 'already owned'", r == {"status": 1, "message": "already owned"}, r)
    r = rcon(s, "giveclothing", {"username": USER})
    check("rcon giveclothing without clothing_id gives status 1", r == {"status": 1, "message": "clothing_id required"}, r)
    # giveitem: items_base 30 is chair_norja (sprite 30, a floor item) and 1 is post.it (a wall item), in base_database.sql and in
    # the e2e fixture.
    before = request_inventory(h)
    check("RequestInventoryItems sends the inventory", before is not None, before)
    r = rcon(s, "giveitem", {"username": USER, "item_id": 30})
    new, refresh = add_habbo_item(h.raw()), h.raw()
    check("rcon giveitem: AddHabboItem marks the new furniture, then InventoryRefresh",
          r == {"status": 0, "message": ""} and new and new[0] == 1 and len(new[1]) == 1
          and refresh and refresh[1][4:] == struct.pack(">H", PKT_INVENTORY_REFRESH), (r, new, refresh))
    after = request_inventory(h)
    chair = next((x for x in after or [] if new and x[0] == new[1][0]), None)
    check("  and the inventory lists it, with what Redis has for it", chair == (chair and chair[0], "S", 30, "0")
          and len(after) == len(before or []) + 1, (chair, after and len(after)))
    r = rcon(s, "giveitem", {"username": USER, "item_id": 1, "extradata": "FFFF33"})
    new = add_habbo_item(h.raw())
    h.raw()
    note = next((x for x in request_inventory(h) or [] if new and x[0] == new[1][0]), None)
    check("rcon giveitem with extradata: a wall item that keeps it", r == {"status": 0, "message": ""}
          and note == (note and note[0], "I", 1, "FFFF33"), (r, note))
    for data, message in (({}, "item_id required"), ({"item_id": 99999999}, "item not found"),
                          ({"item_id": 30, "extradata": 5}, "extradata must be a string")):
        r = rcon(s, "giveitem", {"username": USER, **data})
        check(f"rcon giveitem: {message}", r == {"status": 1, "message": message}, r)
    check("  and the client hears of none of them", nothing_arrives(h, 0.5))
    # The catalog, as scripts/load_catalog.py loads it: catalog_pages 27 is Iced, under Classic Furni Lines (disabled: sent as -1)
    # under Building, and its offer 22, A1 TUN, is one chair_norja (sprite 30) for 2 credits, in base_database.sql and in the e2e fixture. Members do
    # not see Staff (7, min_rank 4).
    h.frame(2, packet(PKT_REQUEST_CATALOG_MODE, pstr("NORMAL")))
    mode, index = h.raw(), catalog_index(h.raw())
    check("RequestCatalogMode: CatalogMode 0, then the pages", body_with(mode, PKT_CATALOG_MODE) is not None
          and mode[1][6:] == struct.pack(">i", 0) and index is not None and index[1] == "NORMAL"
          and index[0].get("Iced") == ("Classic Furni Lines", 27) and index[0].get("Classic Furni Lines", ("",))[0] == "Building"
          and "Staff" not in index[0], (mode, index and len(index[0]), index and index[0].get("Iced")))
    h.frame(2, packet(PKT_REQUEST_CATALOG_PAGE, struct.pack(">ii", 27, -1) + pstr("NORMAL")))
    page = catalog_page(h.raw())
    offer = page and page[2].get(22)
    check("RequestCatalogPage 27: a default_3x3 page with A1 TUN, a chair for 2 credits", page is not None
          and page[:2] == (27, "default_3x3") and offer == (22, "A1 TUN", 2, 0, [("s", 30, 1)]), (page and page[:2], offer))
    h.frame(2, packet(PKT_REQUEST_CATALOG_PAGE, struct.pack(">ii", 7, -1) + pstr("NORMAL")))
    check("  and nothing for Staff, above a member's rank", nothing_arrives(h, 0.5))
    h.frame(2, packet(PKT_REQUEST_CREDITS))
    f = h.raw()
    h.raw()
    balance = int(float(f[1][8:].decode())) if header_of(f) == PKT_USER_CREDITS else None
    before = request_inventory(h) or []
    h.frame(2, packet(PKT_CATALOG_BUY_ITEM, struct.pack(">ii", 27, 22) + pstr("") + struct.pack(">i", 1)))
    frames = [h.raw() for _ in range(4)]
    paid = frames[0] if header_of(frames[0]) == PKT_USER_CREDITS else None
    new = add_habbo_item(frames[1])
    ok = body_with(frames[2], PKT_PURCHASE_OK)
    check("CatalogBuyItem: UserCredits 2 less, AddHabboItem, PurchaseOK with the offer, InventoryRefresh",
          balance is not None and paid is not None and paid[1][8:].decode() == f"{balance - 2}.0" and new and new[0] == 1
          and len(new[1]) == 1 and ok is not None and catalog_offer(ok, False)[:3] == (22, "A1 TUN", 2) and ok.done()
          and header_of(frames[3]) == PKT_INVENTORY_REFRESH, ([header_of(x) for x in frames], balance, paid))
    after = request_inventory(h) or []
    chair = next((x for x in after if new and x[0] == new[1][0]), None)
    check("  and the chair is in the inventory", chair is not None and chair[1:3] == ("S", 30) and len(after) == len(before) + 1,
          (chair, len(after), len(before)))
    time.sleep(1.1)  # past the purchase cooldown
    h.frame(2, packet(PKT_CATALOG_BUY_ITEM, struct.pack(">ii", 27, 99999999) + pstr("") + struct.pack(">i", 1)))
    f = h.raw()
    check("CatalogBuyItem of an offer not on that page: AlertPurchaseFailed", body_with(f, PKT_ALERT_PURCHASE_FAILED) is not None
          and f[1][6:] == struct.pack(">i", 0), f)
    inventory_count = len(request_inventory(h) or [])
    h2, lp = hotel_login(ht)
    effs = effects_list(lp and lp[PKT_USER_EFFECTS_LIST])
    clothes = user_clothes(lp and lp[PKT_USER_CLOTHES])
    check("next login's UserClothes has the clothing", clothes is not None and 3356 in clothes[0] and "clothing_squid" in clothes[1],
          clothes)
    e7 = (effs or {}).get(7)
    check("next login lists the timed effect, none in use", e7 is not None and e7[:2] == (0, 3600) and e7[2] >= 1 and e7[3:] == (0, False), effs)
    check("  and the permanent one", (effs or {}).get(8) == (0, INT32_MAX, 0, 0, True), effs)
    r = rcon(s, "modifysubscription", {"username": USER, "type": "HABBO_CLUB", "action": "add", "duration": 3 * 86400})
    club, perms = user_club(h2.raw()), user_permissions(h2.raw())
    # 7 days or fewer left: Arcturus offers the discount, response type 3 (DISCOUNT_AVAILABLE) for the normal 0
    check("rcon modifysubscription add sends UserClub with 3 days left and the discount offered, and UserPermissions with club level 2",
          r == {"status": 0, "message": ""} and club is not None and club[:2] == (3, 3) and club[3] and club[5] == 3 * 1440
          and perms == (2, 1, False), (r, club, perms))
    r = rcon(s, "modifysubscription", {"username": USER, "type": "HABBO_CLUB", "action": "+", "duration": 86400})
    club, perms = user_club(h2.raw()), user_permissions(h2.raw())
    # a second or two has passed, so just under 4 days are left
    check("  adding again extends the same period", r == {"status": 0, "message": ""} and club and club[0] in (3, 4)
          and 4 * 1440 - 2 <= club[5] <= 4 * 1440 and perms == (2, 1, False), (r, club, perms))
    r = rcon(s, "modifysubscription", {"username": USER, "type": "HABBO_CLUB", "action": "remove"})
    club, perms = user_club(h2.raw()), user_permissions(h2.raw())
    check("  remove with no duration ends it: no days left, club level 0",
          r == {"status": 0, "message": ""} and club and club[0] == 0 and club[5] == 0 and perms == (0, 1, False),
          (r, club, perms))
    for data, message in (({"type": "HABBO_CLUB", "action": "remove"}, "user has no HABBO_CLUB subscription"),
                          ({"type": "VIP", "action": "add", "duration": 1}, "type must be HABBO_CLUB"),
                          ({"type": "HABBO_CLUB", "action": "steal", "duration": 1}, "action must be add, +, remove or -"),
                          ({"type": "HABBO_CLUB", "action": "add", "duration": 0}, "duration must be > 0")):
        r = rcon(s, "modifysubscription", {"username": USER, **data})
        check(f"rcon modifysubscription: {message}", r == {"status": 1, "message": message}, r)
    # progressachievement: AdvancedHorticulturist (981) has 10 levels, each with a credits reward. Each run takes the user up one level.
    h2.frame(2, packet(PKT_REQUEST_ACHIEVEMENTS))
    al = achievement_list(h2.raw())
    e = next((x for x in al[0] if x[0] == 981), None) if al else None
    if e is None or e[8]:
        check("rcon progressachievement: AdvancedHorticulturist in the list, not finished", False, e)
    else:
        level, start, needed, reward, rtype, progress = e[1], e[3], e[4], e[5], e[6], e[7]
        r = rcon(s, "progressachievement", {"username": USER, "achievement_id": 981, "progress": needed - progress})
        frames = []
        try:
            while not frames or header_of(frames[-1]) != PKT_USER_POINTS:
                frames.append(h2.raw(3))
        except TimeoutError:
            pass
        order = [header_of(f) for f in frames]
        unlocked = frames[1][1] if len(frames) > 1 else b""
        check(f"rcon progressachievement to level {level}: AchievementProgress, AchievementUnlocked, the badge, UserPoints",
              r == {"status": 0, "message": "level up"}
              and order in ([PKT_ACHIEVEMENT_PROGRESS, PKT_ACHIEVEMENT_UNLOCKED, PKT_ADD_USER_BADGE, PKT_ADD_HABBO_ITEM, PKT_USER_POINTS],
                            [PKT_ACHIEVEMENT_PROGRESS, PKT_ACHIEVEMENT_UNLOCKED, PKT_ADD_HABBO_ITEM, PKT_USER_POINTS])
              and (PKT_ADD_USER_BADGE in order) == (level == 1)  # level 1 adds the badge; later levels rename it
              and unlocked[6:14] == struct.pack(">ii", 981, level) and pstr(f"ACH_AdvancedHorticulturist{level}") in unlocked
              and struct.unpack(">ii", frames[-1][1][10:18]) == (reward, rtype), (r, order, frames[:2]))
        h2.frame(2, packet(PKT_REQUEST_CREDITS))
        h2.raw()
        cur = dict(user_currency(h2.raw()) or [])
        balance = struct.unpack(">i", frames[-1][1][6:10])[0] if frames else None
        check(f"  RequestCredits' UserCurrency shows the reward's new balance in type {rtype}", cur.get(rtype) == balance, (cur, balance))
        r = rcon(s, "progressachievement", {"username": USER, "achievement_id": 981, "progress": 0})
        f = h2.raw()
        check("  progress 0 sends AchievementProgress only", r == {"status": 0, "message": ""} and header_of(f) == PKT_ACHIEVEMENT_PROGRESS
              and nothing_arrives(h2, 0.5), (r, f))
        h2.frame(2, packet(PKT_REQUEST_ACHIEVEMENTS))
        al = achievement_list(h2.raw())
        e2 = next((x for x in al[0] if x[0] == 981), None) if al else None
        check("  and AchievementList shows the progress and the next level", e2 is not None and e2[7] == needed and e2[3] == needed
              and (e2[1] == level + 1 or e2[8]), e2)
    for data, status, message in (({"achievement_id": 99999999, "progress": 1}, 1, "achievement not found"),
                                  ({"progress": 1}, 1, "achievement_id required"),
                                  ({"achievement_id": 981}, 1, "progress required")):
        r = rcon(s, "progressachievement", {"username": USER, **data})
        check(f"rcon progressachievement: {message}", r == {"status": status, "message": message}, r)
    r = rcon(s, "giveeffect", {"username": "nobody-" + os.urandom(4).hex(), "effect_id": 7})
    check("rcon unknown username gives status 2", r and r["status"] == 2, r)
    r = rcon(s, "giveeffect", {"user_id": 99999, "effect_id": 7})
    check("rcon unknown user_id gives status 2", r and r["status"] == 2, r)
    r = rcon(s, "giveeffect", {"username": USER})
    check("rcon without effect_id gives status 1", r == {"status": 1, "message": "effect_id required"}, r)
    r = rcon(s, "nosuchcommand", {})
    check("rcon unknown key gives status 1", r == {"status": 1, "message": "unknown key"}, r)
    r = rcon_raw(s, b"not json")
    check("rcon invalid JSON gives status 1", r == {"status": 1, "message": "invalid json"}, r)
    r = rcon_raw(s, b"x" * 300)
    check("rcon over-long line gives status 1", r == {"status": 1, "message": "line too long"}, r)
    check("rcon errors send the client nothing", nothing_arrives(h2, 1))
    # Arcturus's RCON messages that go through the hotel's API, with RCON's grants, to the user's connection that is open (h2).
    uid = ud and ud["id"]

    def frames_for(seconds=2):
        """every frame that arrives within seconds"""
        got = []
        try:
            while True:
                f = h2.raw(seconds)
                got.append(f)
                if f is None:
                    break
        except TimeoutError:
            pass
        return got

    def alert_text(f, header):
        b = body_with(f, header)
        return b and b.text()

    r = rcon(s, "alertuser", {"user_id": uid, "message": "rcon says hi"})
    f = h2.raw()
    check("rcon alertuser: an alert to the user", r == {"status": 0, "message": ""} and alert_text(f, PKT_GENERIC_ALERT) == "rcon says hi",
          (r, f))
    r = rcon(s, "alertuser", {"user_id": 99999, "message": "nobody"})
    check("rcon alertuser to nobody gives status 2", r and r["status"] == 2, r)
    r = rcon(s, "hotelalert", {"message": "to everyone"})
    f = h2.raw()
    check("rcon hotelalert: a plain alert to everyone online", r == {"status": 0, "message": ""}
          and alert_text(f, PKT_GENERIC_ALERT) == "to everyone", (r, f))
    r = rcon(s, "hotelalert", {"message": "with a link", "url": "https://example.com/"})
    b = body_with(h2.raw(), PKT_MODERATOR_MESSAGE)
    check("  with a url, a staff alert that links it", r == {"status": 0, "message": ""} and b is not None
          and (b.text(), b.text()) == ("with a link", "https://example.com/"), r)
    r = rcon(s, "givecredits", {"user_id": uid, "credits": 5})
    f = h2.raw()
    check("rcon givecredits: the new balance sent", r == {"status": 0, "message": ""} and header_of(f) == PKT_USER_CREDITS, (r, f))
    code = "R" + os.urandom(3).hex().upper()
    r = rcon(s, "givebadge", {"user_id": uid, "badge": code})
    got = [header_of(f) for f in frames_for()]
    check("rcon givebadge: the badge sent", r == {"status": 0, "message": ""} and PKT_ADD_USER_BADGE in got, (r, got))
    r = rcon(s, "givebadge", {"user_id": uid, "badge": code})
    check("  again: they have it", r == {"status": 1, "message": "already owned: " + code}, r)
    r = rcon(s, "muteuser", {"user_id": uid, "duration": 30})
    got = [header_of(f) for f in frames_for()]
    check("rcon muteuser: muted, and told how long", r == {"status": 0, "message": ""} and PKT_FLOOD_CONTROL in got, (r, got))
    r = rcon(s, "muteuser", {"user_id": uid, "duration": 0})
    got = [header_of(f) for f in frames_for()]
    check("  duration 0 lets them talk again", r == {"status": 0, "message": ""} and PKT_FLOOD_CONTROL in got, (r, got))
    r = rcon(s, "disconnect", {"username": USER})
    f = h2.raw()
    check("rcon disconnect: the connection closed", r == {"status": 0, "message": USER + " disconnected"} and f is None, (r, f))
    r = rcon(s, "disconnect", {"username": USER})
    check("  again: offline", r == {"status": 1, "message": "user offline"}, r)
    api("POST", "/api/logout", token=ht)
    time.sleep(1)  # the user goes offline once the server has closed the socket
    r = rcon(s, "progressachievement", {"username": USER, "achievement_id": 981, "progress": 1})
    check("rcon progressachievement to an offline user: not found, as Arcturus", r == {"status": 2, "message": "user offline"}, r)
    r = rcon(s, "giveeffect", {"username": USER, "effect_id": 7})
    check("rcon giveeffect to an offline user stores it", r == {"status": 0, "message": "user offline; effect stored"}, r)
    r = rcon(s, "giveitem", {"username": USER, "item_id": 30})
    check("rcon giveitem to an offline user stores it", r == {"status": 0, "message": "user offline; item stored"}, r)
    # Packets over the old 512-byte limit: give the offline user the first 150 catalog_clothing ids (some ids have no row, and are
    # left out of UserClothes), then log in.
    replies = [rcon(s, "giveclothing", {"username": USER, "clothing_id": i}) for i in range(1, 151)]
    check("rcon giveclothing x150 to the offline user", all(r and (r["status"] == 0 or r["message"] == "already owned") for r in replies),
          [r for r in replies if not r or (r["status"] != 0 and r["message"] != "already owned")][:3])
    ht = login(60)
    h, lp = hotel_login(ht)
    f = lp and lp[PKT_USER_CLOTHES]
    clothes = user_clothes(f)
    check("UserClothes for 150 items arrives in one packet over 512 bytes",
          clothes is not None and len(clothes[1]) >= 100 and len(f[1]) > 2048, (len(f[1]) if f else f, clothes and len(clothes[1])))
    items = request_inventory(h)
    check("  and the inventory has the item given while offline", items is not None and len(items) == inventory_count + 1,
          (inventory_count, items and len(items)))
    api("POST", "/api/logout", token=ht)
    s.close()

status, _, _ = api("GET", "/api/health")
check("board is still healthy", status == 200, status)
print(f"\n{sum(results)}/{len(results)} checks passed")
sys.exit(0 if all(results) else 1)
