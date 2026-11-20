#!/bin/bash
# (Re)starts the Redis the board reads, in docker, with the port and password from main/secrets.h (scripts/setup_secrets.py --redis).
# It listens on every interface of this computer so the board can reach it: anyone on the network who has the password can use it,
# and the traffic is not encrypted. Data is kept in the container until it is removed, which this script does: reload it after.
set -euo pipefail
cd "$(dirname "$0")"
read -r PORT PASSWORD < <(python3 -c 'import hotel_secrets as s; d = s.read(); print(d["REDIS_PORT"], d["REDIS_PASSWORD"])')
C=esp32-hotel-redis
CONF=$(mktemp)
trap 'rm -f "$CONF"' EXIT
# The password goes in through a config file copied into the container, not the command line, so it does not show up in
# `docker inspect` or ps.
printf 'requirepass %s\nappendonly yes\ndir /data\n' "$PASSWORD" > "$CONF"
docker rm -f "$C" >/dev/null 2>&1 || true
docker create --name "$C" --restart unless-stopped -p "$PORT:6379" redis:7-alpine redis-server /data/redis.conf >/dev/null
docker cp -q "$CONF" "$C:/data/redis.conf"
docker start "$C" >/dev/null
echo "Redis is running on port $PORT (container $C)"
