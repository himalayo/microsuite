#!/bin/bash
# Builds the Linux server (linux/) and runs it with the accounts and Redis settings from main/secrets.h, the same ones the board uses.
#   scripts/linux.sh [PORT [RCON_PORT]]      defaults 8080 and 2323; RCON listens on 127.0.0.1 only
# The secrets go to the server as environment variables, which other users cannot read, rather than as arguments, which they can.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cmake -S "$ROOT/linux" -B "$ROOT/build-linux" -G Ninja >/dev/null
cmake --build "$ROOT/build-linux" | grep -vE "^\[[0-9]+/[0-9]+\] (Building|Linking)" || true
[ -x "$ROOT/build-linux/hotel_server" ] || exit 1

eval "$(cd "$ROOT/scripts" && python3 -c '
import shlex, hotel_secrets
s = hotel_secrets.read()
pairs = {"HOTEL_API_USERNAME": s["API_USERNAME"], "HOTEL_API_PASSWORD": s["API_PASSWORD"]}
if "REDIS_HOST" in s:
    pairs.update(REDIS_HOST=s["REDIS_HOST"], REDIS_PORT=s["REDIS_PORT"], REDIS_PASSWORD=s.get("REDIS_PASSWORD", ""))
for k, v in pairs.items():
    print(f"export {k}={shlex.quote(str(v))}")
')"
export HOTEL_PORT=${1:-8080} HOTEL_RCON_PORT=${2:-2323}
exec "$ROOT/build-linux/hotel_server"
