#!/usr/bin/env python3
"""End-to-end test of the running board, standard library only:  python3 scripts/test_poc.py BOARD_IP"""
import base64, hashlib, http.client, json, os, re, socket, struct, sys, time

HOST = sys.argv[1]
SECRETS = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "main", "secrets.h"), encoding="utf-8").read()
USER = json.loads(re.search(r"#define API_USERNAME (\".*\")", SECRETS)[1])
PASSWORD = json.loads(re.search(r"#define API_PASSWORD (\".*\")", SECRETS)[1])
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(f"{'PASS' if ok else 'FAIL'}  {name}{'  (' + str(detail) + ')' if detail != '' and not ok else ''}")


def api(method, path, body=None, token=None):
    c = http.client.HTTPConnection(HOST, 80, timeout=10)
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
        self.s = socket.create_connection((HOST, 80), timeout=10)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall((f"GET {path} HTTP/1.1\r\nHost: {HOST}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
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
        self.s.settimeout(timeout)
        try:
            a, b = self.exact(2)
            n = b & 127
            if n == 126:
                n = struct.unpack(">H", self.exact(2))[0]
            payload = self.exact(n)
            return None if a & 15 == 8 else (a & 15, payload)
        except (ConnectionError, OSError) as e:
            if isinstance(e, TimeoutError):
                raise
            return None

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
PKT_SECURE_LOGIN_OK = 2419
PKT_USER_HOME_ROOM = 2875
PKT_USER_EFFECTS_LIST = 340


def packet(header, body=b"", length=None):
    """[int32 length of the rest][int16 header][body]"""
    return struct.pack(">iH", 2 + len(body) if length is None else length, header) + body


def pstr(s):
    b = s.encode()
    return struct.pack(">H", len(b)) + b


def hotel_login(token):
    h = WS("/hotel")
    h.frame(2, packet(PKT_SECURE_LOGIN, pstr(token)))
    return h, h.raw()


def is_home_room(f):
    """UserHomeRoom: [int32 home room][int32 room to enter]"""
    return f is not None and f[0] == 2 and f[1][:6] == packet(PKT_USER_HOME_ROOM, bytes(8))[:6] and len(f[1]) == 14


def is_effects_list(f):
    """UserEffectsList for a user with no effects: [int32 count = 0]"""
    return f is not None and f == (2, packet(PKT_USER_EFFECTS_LIST, bytes(4)))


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
check("  then an empty UserEffectsList", is_effects_list(f), f)
w, m = authed_ws(ht)
check("same token also works on /ws", m and m.get("type") == "auth_ok", m)
w.send({"type": "broadcast", "data": "json only"})
check("/ws broadcast reaches /ws", (w.recv() or {}).get("type") == "broadcast")
m = w.recv(8, skip_ticks=False)
check("/ws tick counts only /ws clients", m and m.get("type") == "tick" and m.get("clients") == 1, m)
check("hotel gets no ticks or broadcasts", nothing_arrives(h, 1))
h.frame(2, packet(9999, b"\x01\x02"))
check("unknown hotel packet is ignored, connection stays open", nothing_arrives(h, 1.5))
h2, f = hotel_login(ht)
check("second hotel login for the same user succeeds", f == (2, packet(PKT_SECURE_LOGIN_OK)) and is_home_room(h2.raw()) and is_effects_list(h2.raw()), f)
check("  and closes the first one", h.raw() is None)
check("  while the new one stays open", nothing_arrives(h2, 1.5))
h3, f = hotel_login(ht)
check("a third login replaces the second", f == (2, packet(PKT_SECURE_LOGIN_OK)) and is_home_room(h3.raw()) and is_effects_list(h3.raw()) and h2.raw() is None, f)
api("POST", "/api/logout", token=ht)
check("logout closes the /ws client", (w.recv() or {}).get("type") == "session_ended" and w.closed())
check("logout closes the hotel client without a message", h3.raw() is None)

h, f = hotel_login("f" * 64)
check("hotel login with a bad ticket is closed", f is None, f)
ht = login(60)
for name, data in (("wrong length prefix", packet(PKT_SECURE_LOGIN, pstr(ht), length=99)),
                   ("truncated ticket", packet(PKT_SECURE_LOGIN, struct.pack(">H", 64) + b"ab")),
                   ("packet shorter than a header", b"\x00\x00")):
    h = WS("/hotel")
    h.frame(2, data)
    f = h.raw()
    check(f"hotel {name} is closed", f is None, f)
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

status, _, _ = api("GET", "/api/health")
check("board is still healthy", status == 200, status)
print(f"\n{sum(results)}/{len(results)} checks passed")
sys.exit(0 if all(results) else 1)
