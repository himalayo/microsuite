#!/bin/bash
# Builds the Linux server (linux/) and runs it with the accounts and Redis settings from main/secrets.h, the same ones the board uses.
#   scripts/linux.sh [PORT [RCON_SOCKET]]    defaults 8080 and build-linux/rcon.sock, a Unix socket only this user can open
# HOTEL_RCON_SECRET and HOTEL_RCON_PORT, if set, are passed on: RCON over TCP as well, with that secret (linux/main.cpp).
# The secrets go to the server as environment variables, which other users cannot read, rather than as arguments, which they can.
# HOTEL_SERVER_BIN runs that binary instead of building and running build-linux's: a sanitizer build, say, as
#   HOTEL_SERVER_BIN=build-docker/linux-tsan/hotel_server bench/run.sh --only hotel 200
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=${HOTEL_SERVER_BIN:-}
if [ -z "$BIN" ]; then
    cmake -S "$ROOT/linux" -B "$ROOT/build-linux" -G Ninja >/dev/null
    cmake --build "$ROOT/build-linux" | grep -vE "^\[[0-9]+/[0-9]+\] (Building|Linking)" || true
    BIN=$ROOT/build-linux/hotel_server
fi
[ -x "$BIN" ] || { echo "$BIN: no such server" >&2; exit 1; }

eval "$(cd "$ROOT/scripts" && python3 -c '
import shlex, hotel_secrets
s = hotel_secrets.read()
pairs = {"HOTEL_API_USERNAME": s["API_USERNAME"], "HOTEL_API_PASSWORD": s["API_PASSWORD"]}
if "REDIS_HOST" in s:
    pairs.update(REDIS_HOST=s["REDIS_HOST"], REDIS_PORT=s["REDIS_PORT"], REDIS_PASSWORD=s.get("REDIS_PASSWORD", ""))
for k, v in pairs.items():
    print(f"export {k}={shlex.quote(str(v))}")
')"
export HOTEL_PORT=${1:-8080} HOTEL_RCON_SOCKET=${2:-$ROOT/build-linux/rcon.sock}
exec "$BIN"
