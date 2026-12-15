#!/bin/bash
# Runs the whole test suite but the board's own run of test_poc.py, in containers, so it does not depend on what this machine has
# installed, and CI runs it the same way:
#
#   scripts/docker_check.sh [host|linux|e2e|tsan|fuzz|firmware|all]   default all, in that order
#
#   host      scripts/host_test.sh: the unit tests, and the fuzz targets replayed on their seeds and saved crashes
#   linux     builds the Linux server, starts it (no Redis, nothing saved) and asks /api/health
#   e2e       scripts/test_poc.py, RCON included, against the Linux server on a Redis of its own loaded with test/fixtures/catalog.sql;
#             twice, with a restart between, so the second run is on the hotel the first one saved; the second over TLS, then a
#             certificate replaced while it runs
#   tsan      test_poc.py again, against the server built with ThreadSanitizer: any race reported fails the check
#   fuzz      scripts/fuzz.sh on every target, FUZZ_SECONDS in all (default 60), split evenly between them; building them is extra
#   firmware  scripts/build.sh: the board's firmware, with ESP-IDF's image
#
# All but firmware run in docker/ci.Dockerfile's image (scripts/ci_steps.sh), with the repo mounted at /src and as this user, so what
# they write is this user's; that container may use DOCKER_MEMORY (default 4g). Everything goes in build-docker/, apart from
# build-linux/, build-fuzz/ and firmware/. The checks use throwaway secrets, made afresh in build-docker/ci_secrets.h on every run:
# main/secrets.h, this machine's Redis and its passwords are never used, and the firmware built is not one to flash.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WHAT=${1:-all}
case "$WHAT" in
    host | linux | e2e | tsan | fuzz | firmware | all) ;;
    *) echo "usage: $0 [host|linux|e2e|tsan|fuzz|firmware|all]" >&2; exit 2 ;;
esac
run() { [ "$WHAT" = all ] || [ "$WHAT" = "$1" ]; }

mkdir -p "$ROOT/build-docker"
SECRETS=$ROOT/build-docker/ci_secrets.h
python3 - "$SECRETS" <<'EOF'
import os, secrets, sys
fd = os.open(sys.argv[1], os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
with os.fdopen(fd, "w") as f:
    f.write("#pragma once\n// Throwaway settings for scripts/docker_check.sh, made afresh on every run\n")
    f.write('#define WIFI_SSID "ci-no-network"\n')
    f.write(f'#define WIFI_PASSWORD "{secrets.token_hex(8)}"\n')
    f.write('#define API_USERNAME "admin"\n')
    f.write(f'#define API_PASSWORD "{secrets.token_urlsafe(18)}"\n')
    f.write('#define REDIS_HOST "127.0.0.1"\n#define REDIS_PORT 6390\n')
    f.write(f'#define REDIS_PASSWORD "{secrets.token_urlsafe(18)}"\n')
EOF

steps=()
for s in host linux e2e tsan fuzz; do if run "$s"; then steps+=("$s"); fi; done
if [ ${#steps[@]} -gt 0 ]; then
    docker build -q -t hotel-ci -f "$ROOT/docker/ci.Dockerfile" "$ROOT/docker" >/dev/null
    TTY=()
    if [ -t 1 ]; then TTY=(-t); fi
    for s in "${steps[@]}"; do
        docker run --rm "${TTY[@]}" --init --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$ROOT:/src" --memory="${DOCKER_MEMORY:-4g}" \
            -e HOTEL_SECRETS_FILE=/src/build-docker/ci_secrets.h -e LINUX_BUILD=/src/build-docker/linux \
            -e FUZZ_OUT=/src/build-docker/fuzz -e FUZZ_SECONDS="${FUZZ_SECONDS:-60}" -e FUZZ_JOBS="${FUZZ_JOBS:-1}" -e HOTEL_BUILD_JOBS="${HOTEL_BUILD_JOBS:-}" \
            hotel-ci scripts/ci_steps.sh "$s"
    done
fi

if run firmware; then
    echo "==== firmware"
    HOTEL_SECRETS_FILE=$SECRETS FIRMWARE_OUT=$ROOT/build-docker/firmware "$ROOT/scripts/build.sh" | tail -3
fi
echo "==== $WHAT: passed"
