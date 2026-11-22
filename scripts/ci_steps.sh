#!/bin/bash
# The checks scripts/docker_check.sh runs inside its container (docker/ci.Dockerfile), with the repo at /src. Not for running by
# hand: it starts its own Redis and servers on fixed ports, and expects the environment docker_check.sh sets.
#
#   scripts/ci_steps.sh host|linux|e2e|fuzz|all
set -euo pipefail
WHAT=$1
: "${HOTEL_SECRETS_FILE:?} ${LINUX_BUILD:?} ${FUZZ_SECONDS:?}"
run() { [ "$WHAT" = all ] || [ "$WHAT" = "$1" ]; }
secret() { python3 -c "import sys; sys.path.insert(0, 'scripts'); import hotel_secrets; print(hotel_secrets.read()['$1'])"; }

PORT=18080
RCON_PORT=12390

build_server() {
    cmake -S linux -B "$LINUX_BUILD" -G Ninja >/dev/null
    # pipefail: a failed build fails here, rather than testing the last binary that built. grep finding nothing is fine.
    cmake --build "$LINUX_BUILD" | { grep -vE "^\[[0-9]+/[0-9]+\] (Building|Linking)" || true; }
}

# Starts the server in the background, with what it is given in the environment, and waits until it is ready. SERVER is its pid.
start_server() {
    local log=$1
    shift
    env HOTEL_API_USERNAME="$(secret API_USERNAME)" HOTEL_API_PASSWORD="$(secret API_PASSWORD)" HOTEL_PORT=$PORT HOTEL_THREADS=2 \
        "$@" "$LINUX_BUILD/hotel_server" >"$log" 2>&1 &
    SERVER=$!
    for _ in $(seq 300); do
        if grep -qs "READY" "$log"; then return 0; fi
        if ! kill -0 "$SERVER" 2>/dev/null; then break; fi
        sleep 0.1
    done
    echo "the server did not start:"
    cat "$log"
    return 1
}

SERVER=
stop_server() {
    if [ -z "$SERVER" ]; then return 0; fi
    kill "$SERVER" 2>/dev/null || true
    wait "$SERVER" 2>/dev/null || true
    SERVER=
}
trap stop_server EXIT

if run host; then
    echo "==== host tests"
    scripts/host_test.sh
fi

if run linux; then
    echo "==== Linux server: builds, starts, answers /api/health"
    build_server
    start_server "$LINUX_BUILD/smoke.log" HOTEL_PERSIST=0
    python3 -c "import urllib.request as u; exit(b'\"ok\"' not in u.urlopen('http://127.0.0.1:$PORT/api/health', timeout=5).read())"
    stop_server
    echo "started, and /api/health answered"
fi

if run e2e; then
    echo "==== end to end: test_poc.py against the Linux server, on a Redis loaded with test/fixtures/catalog.sql"
    build_server
    # Redis in this container only, on localhost, kept in memory: each run starts from nothing.
    redis-server --port "$(secret REDIS_PORT)" --bind 127.0.0.1 --requirepass "$(secret REDIS_PASSWORD)" --save "" \
        --appendonly no --dir /tmp --daemonize yes --logfile /tmp/redis.log
    export REDISCLI_AUTH=$(secret REDIS_PASSWORD)  # redis-cli's password, off its command line
    for _ in $(seq 50); do
        if redis-cli -p "$(secret REDIS_PORT)" ping 2>/dev/null | grep -q PONG; then break; fi
        sleep 0.1
    done
    for loader in achievements clothing navigator room_models; do python3 "scripts/load_$loader.py" test/fixtures/catalog.sql; done
    redis=(REDIS_HOST=127.0.0.1 REDIS_PORT="$(secret REDIS_PORT)" REDIS_PASSWORD="$(secret REDIS_PASSWORD)" HOTEL_RCON_PORT=$RCON_PORT)
    # Twice, with a restart between: the second run is on the hotel the first one saved, loaded back.
    for pass in 1 2; do
        start_server "$LINUX_BUILD/e2e$pass.log" "${redis[@]}"
        grep -h "persist: loaded" "$LINUX_BUILD/e2e$pass.log" | sed 's/^.*persist: /run '"$pass"': /'
        python3 scripts/test_poc.py "127.0.0.1:$PORT" "tcp:127.0.0.1:$RCON_PORT" | { grep -E "FAIL|checks passed" || true; }
        stop_server
    done
    redis-cli -p "$(secret REDIS_PORT)" shutdown nosave >/dev/null 2>&1 || true
fi

if run fuzz; then
    targets=$(ls test/fuzz/*_fuzz.cpp | wc -l)
    each=$((FUZZ_SECONDS / targets > 0 ? FUZZ_SECONDS / targets : 1))
    echo "==== fuzzing, $FUZZ_SECONDS s: $each s for each of $targets targets"
    scripts/fuzz.sh "" "$each"
fi
