#!/usr/bin/env python3
"""A few users on the board at once, and its heap after each step:
python3 scripts/board_load.py HOST[:PORT] [--users N] [--furni N] [--serial-logins]

N users (default 5) log in at once (one after another with --serial-logins), each on its own account, and open the catalogue;
each buys --furni (default 2) of the first floor item the catalogue sells for credits; the first creates a room; all enter it;
the owner gives the others rights; each places its items, and every user in the room must see every one arrive. Then they pick
them up, the room is deleted and all log out. After each step the board's heap is read from /ws's tick (free_heap,
min_free_heap: the lowest since boot, largest_block), so the table shows what each step costs. With no page the catalogue sells
from, nothing is bought or placed, and the rest still runs.

The accounts are board-load-1..N, registered when they have none yet (the board keeps them in RAM, so a reboot forgets them): a
board with the default limit of 3 registrations an hour per client needs HOTEL_REGISTRATIONS_PER_HOUR 0 in its secrets for 5
users. New users have 2500 credits. Standard library only."""
import argparse, atexit, base64, hashlib, http.client, json, os, queue, socket, struct, sys, threading, time

PASSWORD = "board-load-password"
TOKENS = []  # every session this run made, logged out when it ends: the board keeps few (HOTEL_MAX_SESSIONS)

# Client to server
SECURE_LOGIN, USER_DATA_REQUEST = 2419, 357
REQUEST_CATALOG_MODE, REQUEST_CATALOG_PAGE, CATALOG_BUY_ITEM = 1195, 412, 3492
CREATE_ROOM, ROOM_ENTER, FURNITURE_ALIASES, ROOM_GIVE_RIGHTS = 2752, 2312, 3898, 808
PLACE_ITEM, PICKUP_ITEM, DELETE_ROOM = 1258, 3456, 532
# Server to client
SECURE_LOGIN_OK, USER_DATA = 2491, 2725
CATALOG_PAGES_LIST, CATALOG_PAGE, ADD_HABBO_ITEM, PURCHASE_OK, ALERT_PURCHASE_FAILED = 1032, 804, 2103, 869, 1404
ROOM_CREATED, ROOM_HEIGHT_MAP, ROOM_USERS, FLOOR_ITEM_ADD, FLOOR_ITEM_REMOVE = 1304, 1301, 374, 1534, 2703


class Body:
    """Reads a packet body's fields in order"""
    def __init__(self, b):
        self.b, self.pos = b, 0

    def take(self, fmt):
        v = struct.unpack_from(fmt, self.b, self.pos)
        self.pos += struct.calcsize(fmt)
        return v[0]

    def i32(self):
        return self.take(">i")

    def boolean(self):
        return self.take(">?")

    def text(self):
        n = self.take(">H")
        self.pos += n
        return self.b[self.pos - n:self.pos].decode(errors="replace")


def catalog_pages(body):
    """CatalogPagesList's enabled page ids, in the tree's order"""
    b, ids = Body(body), []

    def node():
        b.boolean(), b.i32()
        page_id = b.i32()
        b.text(), b.text()
        for _ in range(b.i32()):
            b.i32()
        if page_id > 0:
            ids.append(page_id)
        for _ in range(b.i32()):
            node()

    node()
    return ids


def floor_offer(body):
    """The first offer on a CatalogPage that is one floor item for credits alone: its id, or None"""
    b = Body(body)
    b.i32(), b.text(), b.text()
    for _ in range(b.i32()):
        b.text()
    for _ in range(b.i32()):
        b.text()
    for _ in range(b.i32()):
        offer_id, _, _, credits, points, _, _ = b.i32(), b.text(), b.boolean(), b.i32(), b.i32(), b.i32(), b.boolean()
        products = []
        for _ in range(b.i32()):
            kind = b.text()
            if kind == "b":
                b.text()
                products.append(kind)
                continue
            b.i32(), b.text()
            amount, limited = b.i32(), b.boolean()
            if limited:
                b.i32(), b.i32()
            products.append(kind if amount == 1 else "many")
        b.i32(), b.boolean(), b.boolean(), b.text()
        if products == ["s"] and 0 < credits <= 100 and points == 0:
            return offer_id
    return None


def pstr(s):
    b = s.encode()
    return struct.pack(">H", len(b)) + b


class WS:
    """A WebSocket client; a thread reads its frames into a queue"""
    def __init__(self, path):
        self.s = socket.create_connection((HOST, PORT), timeout=10)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall((f"GET {path} HTTP/1.1\r\nHost: {HOST}:{PORT}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                        f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
        head = b""
        while b"\r\n\r\n" not in head:
            c = self.s.recv(1)
            if not c:
                raise ConnectionError(f"{path}: handshake closed")
            head += c
        status = head.split(b"\r\n")[0].decode(errors="replace")
        if " 101 " not in status:
            raise ConnectionError(f"{path}: {status}")
        accept = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest())
        if accept not in head:
            raise ConnectionError(f"{path}: wrong Sec-WebSocket-Accept")
        self.s.settimeout(None)
        self.frames = queue.Queue()
        self.lock = threading.Lock()
        threading.Thread(target=self.read, daemon=True).start()

    def exact(self, n):
        b = b""
        while len(b) < n:
            c = self.s.recv(n - len(b))
            if not c:
                raise ConnectionError("closed")
            b += c
        return b

    def read(self):
        try:
            while True:
                a, b = self.exact(2)
                n = b & 127
                if n == 126:
                    n = struct.unpack(">H", self.exact(2))[0]
                elif n == 127:
                    n = struct.unpack(">Q", self.exact(8))[0]
                payload = self.exact(n)
                if a & 15 == 8:
                    break
                self.frames.put((a & 15, payload))
        except OSError:
            pass
        self.frames.put(None)

    def frame(self, opcode, payload):
        mask = os.urandom(4)
        n = len(payload)
        size = bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack(">H", n)
        with self.lock:
            self.s.sendall(bytes([0x80 | opcode]) + size + mask + bytes(x ^ mask[i % 4] for i, x in enumerate(payload)))

    def close(self):
        try:
            self.frame(8, b"")
        except OSError:
            pass
        self.s.close()


def api(method, path, body=None, token=None):
    c = http.client.HTTPConnection(HOST, PORT, timeout=15)
    headers = {"Content-Type": "application/json"} if body is not None else {}
    if token:
        headers["Authorization"] = "Bearer " + token
    c.request(method, path, None if body is None else json.dumps(body), headers)
    r = c.getresponse()
    raw = r.read()
    c.close()
    try:
        return r.status, json.loads(raw)
    except ValueError:
        return r.status, {}


def token_for(name):
    """A session token for name, registered when it has no account yet. The board hashes one password at a time and answers
    503 busy (Retry-After: 1) to the rest, so a login that gets it waits and asks again, as a client would."""
    def ask(path):
        for _ in range(30):
            status, body = api("POST", path, {"username": name, "password": PASSWORD, "ttl_s": 300})
            if status != 503:
                return status, body
            time.sleep(1)
        return status, body

    # Registering first: a login to a name with no account counts as a failed guess, and locks this client out.
    status, body = ask("/api/register")
    if status == 409:
        status, body = ask("/api/login")
    if status not in (200, 201) or "token" not in body:
        raise RuntimeError(f"{name}: login or register gave {status} {body}")
    TOKENS.append(body["token"])
    return body["token"]


@atexit.register
def log_out():
    for t in TOKENS:
        try:
            api("POST", "/api/logout", token=t)
        except OSError:
            pass


class Habbo:
    """A /hotel connection; every packet it gets is kept, by header, for the step that waits for it"""
    def __init__(self, name):
        self.name, self.token, self.id = name, token_for(name), None
        self.ws = WS("/hotel")
        self.got = {}  # header: [bodies]
        self.items = []  # the furniture bought
        self.problems = []

    def send(self, header, body=b""):
        self.ws.frame(2, struct.pack(">iH", 2 + len(body), header) + body)

    def pump(self, timeout):
        """Reads what has come in, waiting up to timeout for the first; False once the connection has closed"""
        try:
            f = self.ws.frames.get(timeout=timeout)
        except queue.Empty:
            return True
        while f is not None:
            if f[0] == 2 and len(f[1]) >= 6:
                self.got.setdefault(struct.unpack(">H", f[1][4:6])[0], []).append(f[1][6:])
            try:
                f = self.ws.frames.get_nowait()
            except queue.Empty:
                return True
        return False

    def wait(self, header, count=1, timeout=10):
        """The first count bodies with header, taken out, or None after timeout"""
        deadline = time.monotonic() + timeout
        if count <= 0:
            return []
        while len(self.got.get(header, [])) < count:
            left = deadline - time.monotonic()
            if left <= 0 or not self.pump(left):
                self.problems.append(f"no {count}x {header} (got {len(self.got.get(header, []))})")
                return None
        bodies = self.got[header][:count]
        del self.got[header][:count]
        return bodies

    def settle(self, quiet=0.5, limit=5):
        """Reads until nothing has come for quiet seconds"""
        deadline = time.monotonic() + limit
        while time.monotonic() < deadline:
            n = sum(len(v) for v in self.got.values())
            self.pump(quiet)
            if sum(len(v) for v in self.got.values()) == n:
                return


class Heap:
    """/ws's tick, every 5 s: the board's heap"""
    def __init__(self, token):
        self.ws = WS("/ws")
        self.ws.frame(1, json.dumps({"type": "auth", "token": token}).encode())
        self.latest, self.at = None, 0.0
        self.cv = threading.Condition()
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        while (f := self.ws.frames.get()) is not None:
            if f[0] != 1:
                continue
            m = json.loads(f[1])
            if m.get("type") == "tick":
                with self.cv:
                    self.latest, self.at = m, time.monotonic()
                    self.cv.notify_all()

    def sample(self):
        """The first tick after now (up to 7 s)"""
        since = time.monotonic()
        with self.cv:
            self.cv.wait_for(lambda: self.at > since, timeout=7)
            return self.latest if self.at > since else None


def at_once(users, step):
    """step(user) for every user, each on its own thread"""
    errors = []

    def run(u):
        try:
            step(u)
        except Exception as e:  # noqa: BLE001: reported with the step
            errors.append(f"{u.name}: {e!r}")

    threads = [threading.Thread(target=run, args=(u,)) for u in users]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    return errors


def main():
    global HOST, PORT
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("host")
    p.add_argument("--users", type=int, default=5)
    p.add_argument("--furni", type=int, default=2)
    p.add_argument("--serial-logins", action="store_true", help="log the users in one after another, not all at once")
    a = p.parse_args()
    HOST, _, port = a.host.partition(":")
    PORT = int(port or 80)

    rows, failed = [], []
    heap = Heap(token_for("board-load-1"))

    def note(step, errors=()):
        tick = heap.sample()
        rows.append((step, tick))
        failed.extend(f"{step}: {e}" for e in errors)
        mark = "ok  " if not errors else "FAIL"
        free = f"free {tick['free_heap']:>7}  min {tick['min_free_heap']:>7}  block {tick['largest_block']:>6}" if tick else "no tick"
        print(f"{mark} {step:<34} {free}  clients {tick['clients'] if tick else '?'}", flush=True)
        for e in errors:
            print(f"       {e}")

    note("before (one /ws client)")
    users = []

    def log_in(i):
        u = Habbo(f"board-load-{i + 1}")
        u.send(SECURE_LOGIN, pstr(u.token))
        if u.wait(SECURE_LOGIN_OK) is None:
            raise RuntimeError("no SecureLoginOK")
        u.send(USER_DATA_REQUEST)
        data = u.wait(USER_DATA)
        u.id = struct.unpack(">i", data[0][:4])[0] if data else None
        u.settle()
        users.append(u)

    errors = []
    threads = [threading.Thread(target=_guard, args=(errors, f"board-load-{i + 1}", log_in, i)) for i in range(a.users)]
    for t in threads:
        t.start()
        if a.serial_logins:
            t.join()
    for t in threads:
        t.join()
    users.sort(key=lambda u: u.name)
    note(f"{len(users)} logged in", errors)
    if not users:
        sys.exit("nobody logged in")

    # The first page with an offer of one floor item for credits: the one everybody opens and buys from.
    pages = users[0]
    pages.send(REQUEST_CATALOG_MODE, pstr("NORMAL"))
    index = pages.wait(CATALOG_PAGES_LIST)
    shop = None
    for page_id in catalog_pages(index[0]) if index else []:
        pages.send(REQUEST_CATALOG_PAGE, struct.pack(">ii", page_id, -1) + pstr("NORMAL"))
        got = pages.wait(CATALOG_PAGE, timeout=3)
        offer = got and floor_offer(got[0])
        if offer:
            shop = (page_id, offer)
            break
    pages.problems.clear()  # pages without an answer (above the user's rank) are skipped
    if not shop:  # the rest still runs, without furniture
        note("catalogue opened", ["no page with a floor item for credits: nothing is bought or placed"])

    def catalogue(u):
        u.send(REQUEST_CATALOG_MODE, pstr("NORMAL"))
        u.wait(CATALOG_PAGES_LIST)
        u.send(REQUEST_CATALOG_PAGE, struct.pack(">ii", shop[0], -1) + pstr("NORMAL"))
        u.wait(CATALOG_PAGE)
        u.settle()

    if shop:
        note(f"catalogue opened (page {shop[0]}, offer {shop[1]})", at_once(users, catalogue) + problems(users))

    def buy(u):
        for n in range(a.furni):
            if n:
                time.sleep(1.2)  # past the purchase cooldown
            u.send(CATALOG_BUY_ITEM, struct.pack(">ii", *shop) + pstr("") + struct.pack(">i", 1))
            added = u.wait(ADD_HABBO_ITEM)
            if not added:
                failed_too = u.got.get(ALERT_PURCHASE_FAILED)
                raise RuntimeError("purchase failed" if failed_too else "no AddHabboItem")
            body = added[0]  # [1 category][category][n][ids]
            u.items += [struct.unpack(">i", body[12 + 4 * k:16 + 4 * k])[0] for k in range(struct.unpack(">i", body[8:12])[0])]
            u.wait(PURCHASE_OK)
        u.settle()

    if shop:
        note(f"{a.furni} item(s) each bought", at_once(users, buy) + problems(users))

    owner = users[0]
    owner.send(CREATE_ROOM, pstr("Board load") + pstr("board_load.py") + pstr("model_a") + struct.pack(">iii", 1, 25, 0))
    created = owner.wait(ROOM_CREATED)
    if not created:
        note("room created", problems(users) or ["no RoomCreated"])
        sys.exit(1)
    room_id = struct.unpack(">i", created[0][:4])[0]
    note(f"room {room_id} created")

    def enter(u):
        u.send(ROOM_ENTER, struct.pack(">i", room_id) + pstr(""))
        u.settle()
        u.send(FURNITURE_ALIASES)
        u.wait(ROOM_HEIGHT_MAP)
        u.settle()

    errors = at_once(users, enter) + problems(users)
    for u in users[1:]:
        owner.send(ROOM_GIVE_RIGHTS, struct.pack(">i", u.id))
    at_once(users, lambda u: u.settle())
    note(f"{len(users)} in the room, rights given", errors + problems(users))

    for u in users:
        u.got.pop(FLOOR_ITEM_ADD, None)

    def place(u):
        row = users.index(u)
        for k, item in enumerate(u.items):
            u.send(PLACE_ITEM, pstr(f"{item} {4 + k} {6 + row} 0"))
            time.sleep(0.3)

    errors = at_once(users, place)
    total = sum(len(u.items) for u in users)
    errors += at_once(users, lambda u: u.wait(FLOOR_ITEM_ADD, total, timeout=15) and None) + problems(users)
    note(f"{total} items placed, all seen by all", errors)

    note("held 5 s")

    def pick_up(u):
        for item in u.items:
            u.send(PICKUP_ITEM, struct.pack(">ii", 10, item))
            time.sleep(0.3)

    errors = at_once(users, pick_up)
    errors += at_once(users, lambda u: u.wait(FLOOR_ITEM_REMOVE, total, timeout=15) and None) + problems(users)
    note("items picked up", errors)

    owner.send(DELETE_ROOM, struct.pack(">i", room_id))
    at_once(users, lambda u: u.settle())
    note("room deleted")

    for u in users:
        u.ws.close()
    time.sleep(2)
    note("all logged out")
    heap.ws.close()

    first, low = rows[0][1], min((t["min_free_heap"] for _, t in rows if t), default=None)
    peak = min((t["free_heap"] for _, t in rows if t), default=None)
    if first and peak is not None:
        print(f"\nlowest free heap seen at a step: {peak} ({first['free_heap'] - peak} under the start); lowest since boot: {low}")
    print("passed" if not failed else f"{len(failed)} step problem(s)")
    sys.exit(0 if not failed else 1)


def _guard(errors, name, f, *args):
    try:
        f(*args)
    except Exception as e:  # noqa: BLE001: reported with the step
        errors.append(f"{name}: {e!r}")


def problems(users):
    """The waits that timed out since the last call, by user"""
    out = [f"{u.name}: {p}" for u in users for p in u.problems]
    for u in users:
        u.problems.clear()
    return out


if __name__ == "__main__":
    main()
