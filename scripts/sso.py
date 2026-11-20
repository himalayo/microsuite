#!/usr/bin/env python3
"""Prints an SSO ticket (a session token from POST /api/login) for Nitro, and nothing else on stdout:

    python3 scripts/sso.py               # finds the board on the local network
    python3 scripts/sso.py HOST[:PORT]   # a given server, e.g. localhost:8080 for scripts/linux.sh
    python3 scripts/sso.py --ttl 300     # a shorter session (seconds; the server caps it at 900)

    xdg-open "http://localhost:3000/?sso=$(python3 scripts/sso.py)"

The username and password come from main/secrets.h. To find the board, it tries the address that worked last time (kept in
~/.cache/esp32-hotel/board_ip), then every address on the /24 of this computer's default route. The password is only sent to a
host whose GET /api/health answers exactly as the hotel's does, never to whatever else on the network has port 80 open. Progress
and errors go to stderr. Standard library only."""
import argparse, concurrent.futures, http.client, ipaddress, json, os, socket, subprocess, sys

import hotel_secrets

CACHE = os.path.join(os.path.expanduser("~"), ".cache", "esp32-hotel", "board_ip")


def log(msg):
    print(msg, file=sys.stderr)


def try_login(host, port, user, password, ttl, timeout=3):
    """The token, or None when host:port is not this hotel or refuses the login"""
    body = {"username": user, "password": password}
    if ttl:
        body["ttl_s"] = ttl
    try:
        c = http.client.HTTPConnection(host, port, timeout=timeout)
        c.request("POST", "/api/login", json.dumps(body), {"Content-Type": "application/json"})
        r = c.getresponse()
        data = r.read()
        c.close()
        return json.loads(data).get("token") if r.status == 200 else None
    except (OSError, ValueError, http.client.HTTPException):
        return None


def looks_like_hotel(host, port=80, timeout=0.5):
    """True when GET /api/health answers as the hotel's does: 200 and {"status": "ok", "uptime_s": <int>}, nothing else. Sends no
    credentials."""
    try:
        socket.create_connection((host, port), timeout=timeout).close()
        c = http.client.HTTPConnection(host, port, timeout=2)
        c.request("GET", "/api/health")
        r = c.getresponse()
        data = r.read(256)
        c.close()
        body = json.loads(data) if r.status == 200 else None
    except (OSError, ValueError, http.client.HTTPException):
        return False
    return isinstance(body, dict) and body.keys() == {"status", "uptime_s"} and body["status"] == "ok" \
        and isinstance(body["uptime_s"], int)


def local_network():
    """This computer's address and the /24 around it, on the interface of the default route"""
    route = subprocess.run(["ip", "-4", "route", "get", "1.1.1.1"], capture_output=True, text=True).stdout.split()
    if "src" not in route:
        sys.exit("no default route: give the board's address, e.g. scripts/sso.py 192.168.1.88")
    me = route[route.index("src") + 1]
    return me, ipaddress.ip_network(me + "/24", strict=False)


def main():
    p = argparse.ArgumentParser(description="Prints an SSO ticket for Nitro.")
    p.add_argument("host", nargs="?", help="HOST[:PORT] of the server; default: find the board on the local network")
    p.add_argument("--ttl", type=int, help="session lifetime in seconds (default and maximum 900)")
    args = p.parse_args()

    cfg = hotel_secrets.read()
    user, password = cfg["API_USERNAME"], cfg["API_PASSWORD"]

    if args.host:
        host, _, port = args.host.partition(":")
        token = try_login(host, int(port or 80), user, password, args.ttl)
        if not token:
            sys.exit(f"{args.host} did not accept the login from main/secrets.h")
        print(token)
        return

    try:
        with open(CACHE) as f:
            cached = f.read().strip()
    except OSError:
        cached = ""
    if cached and looks_like_hotel(cached):
        token = try_login(cached, 80, user, password, args.ttl)
        if token:
            print(token)
            return
        log(f"the board is no longer at {cached}; looking for it")

    me, net = local_network()
    log(f"looking for the board on {net}")
    hosts = [str(h) for h in net.hosts() if str(h) not in (me, cached)]
    with concurrent.futures.ThreadPoolExecutor(64) as pool:
        candidates = [h for h, ok in zip(hosts, pool.map(looks_like_hotel, hosts)) if ok]
    for host in candidates:
        token = try_login(host, 80, user, password, args.ttl)
        if token:
            log(f"found the board at {host}")
            os.makedirs(os.path.dirname(CACHE), exist_ok=True)
            with open(CACHE, "w") as f:
                f.write(host + "\n")
            print(token)
            return
    if not candidates:
        sys.exit(f"no hotel found on {net}: is the board on? Or give its address, e.g. scripts/sso.py 192.168.1.88")
    sys.exit(f"the hotel at {', '.join(candidates)} did not accept the login from main/secrets.h")


if __name__ == "__main__":
    main()
