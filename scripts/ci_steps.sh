#!/bin/bash
# The checks scripts/docker_check.sh runs inside its container (docker/ci.Dockerfile), with the repo at /src. Not for running by
# hand: it starts its own Redis and servers on fixed ports, and expects the environment docker_check.sh sets.
#
#   scripts/ci_steps.sh host|linux|e2e|tsan|fuzz|all
set -euo pipefail
WHAT=$1
: "${HOTEL_SECRETS_FILE:?} ${LINUX_BUILD:?} ${FUZZ_SECONDS:?}"
run() { [ "$WHAT" = all ] || [ "$WHAT" = "$1" ]; }
. scripts/jobs.sh
export CMAKE_BUILD_PARALLEL_LEVEL
CMAKE_BUILD_PARALLEL_LEVEL=$(build_jobs)  # cmake --build's ninja -j: the container's memory, not its CPUs
secret() { python3 -c "import sys; sys.path.insert(0, 'scripts'); import hotel_secrets; print(hotel_secrets.read()['$1'])"; }

PORT=18080
RCON_PORT=12390
# RCON over TCP, with a secret made afresh for each run; or on a Unix socket, this user's alone, without one.
RCON_SECRET=$(python3 -c "import secrets; print(secrets.token_urlsafe(24))")
RCON_TCP_ENV=(HOTEL_RCON_PORT=$RCON_PORT HOTEL_RCON_SECRET="$RCON_SECRET")

# build_server [DIR [cmake options]]: the Linux server, in LINUX_BUILD by default. SERVER_BIN is the binary built.
build_server() {
    local dir=${1:-$LINUX_BUILD}
    shift || true
    cmake -S linux -B "$dir" -G Ninja "$@" >/dev/null
    # pipefail: a failed build fails here, rather than testing the last binary that built. grep finding nothing is fine.
    cmake --build "$dir" | { grep -vE "^\[[0-9]+/[0-9]+\] (Building|Linking)" || true; }
    SERVER_BIN=$dir/hotel_server
}

# A Redis in this container only, on localhost, kept in memory, loaded with the catalog fixture: each run starts from nothing.
start_redis() {
    export REDISCLI_AUTH
    REDISCLI_AUTH=$(secret REDIS_PASSWORD)  # redis-cli's password, off its command line
    redis-server --port "$(secret REDIS_PORT)" --bind 127.0.0.1 --requirepass "$REDISCLI_AUTH" --save "" \
        --appendonly no --dir /tmp --daemonize yes --logfile /tmp/redis.log
    for _ in $(seq 50); do
        if redis-cli -p "$(secret REDIS_PORT)" ping 2>/dev/null | grep -q PONG; then break; fi
        sleep 0.1
    done
    for loader in achievements catalog clothing furniture group_parts navigator room_models; do
        python3 "scripts/load_$loader.py" test/fixtures/catalog.sql
    done
    # What load_furniture.py wrote, as hotel/items/definitions.hpp reads it: a hash per row, and by_name the lower of two ids.
    local furni by_name
    furni=$(redis-cli -p "$(secret REDIS_PORT)" --scan --pattern "furni:[0-9]*" | wc -l)
    by_name=$(redis-cli -p "$(secret REDIS_PORT)" hget furni:by_name diamond_painting2)
    if [ "$furni" != "$(grep -c "^INSERT INTO \`items_base\`" test/fixtures/catalog.sql)" ] || [ "$by_name" != 45470 ]; then
        echo "load_furniture.py: $furni furni:<id> keys, furni:by_name diamond_painting2 is $by_name"
        return 1
    fi
    # What load_catalog.py wrote, as hotel/catalog/catalog.hpp reads it: offer 22 on page 27, to buy, after the page's rank and layout.
    local offer
    offer=$(redis-cli -p "$(secret REDIS_PORT)" hget catalog:offer 27:22 | cut -f1-5 | tr '\t' ' ')
    if [ "$offer" != "1 default_3x3 22 27 A1 TUN" ]; then
        echo "load_catalog.py: catalog:offer 27:22 is '$offer'"
        return 1
    fi
    REDIS_ENV=(REDIS_HOST=127.0.0.1 REDIS_PORT="$(secret REDIS_PORT)" REDIS_PASSWORD="$REDISCLI_AUTH")
}

stop_redis() { redis-cli -p "$(secret REDIS_PORT)" shutdown nosave >/dev/null 2>&1 || true; }

# Starts the server in the background, with what it is given in the environment, and waits until it is ready. SERVER is its pid.
start_server() {
    local log=$1
    shift
    # Emptied here: the server's own redirection empties it only once it has started, and a READY left from the last run would
    # end the wait below before this server listens.
    : >"$log"
    env HOTEL_API_USERNAME="$(secret API_USERNAME)" HOTEL_API_PASSWORD="$(secret API_PASSWORD)" HOTEL_PORT=$PORT HOTEL_THREADS=2 \
        "$@" "$SERVER_BIN" >"$log" 2>&1 &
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
    start_redis
    # Twice, with a restart between: the second run is on the hotel the first one saved, loaded back, and over TLS (https and wss),
    # with certificates made here for 127.0.0.1.
    tls=$LINUX_BUILD/tls
    rm -rf "$tls"
    mkdir -p "$tls"
    for name in a b; do
        openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -days 2 -subj "/CN=hotel-$name" \
            -addext "subjectAltName=IP:127.0.0.1" -keyout "$tls/$name.key" -out "$tls/$name.crt" 2>/dev/null
    done
    cp "$tls/a.crt" "$tls/live.crt"
    cp "$tls/a.key" "$tls/live.key"
    # RCON: the first run on a Unix socket, the second over TCP with its secret.
    rcon_socket=$LINUX_BUILD/rcon.sock
    for pass in 1 2; do
        pass_env=(HOTEL_RCON_SOCKET="$rcon_socket")
        if [ $pass = 2 ]; then pass_env=(HOTEL_TLS_CERT="$tls/live.crt" HOTEL_TLS_KEY="$tls/live.key" "${RCON_TCP_ENV[@]}"); fi
        start_server "$LINUX_BUILD/e2e$pass.log" "${REDIS_ENV[@]}" "${pass_env[@]}"
        grep -h "persist: loaded" "$LINUX_BUILD/e2e$pass.log" | sed 's/^.*persist: /run '"$pass"': /'
        if [ $pass = 1 ]; then
            echo "run 1, RCON on a Unix socket:"
            python3 scripts/test_poc.py "127.0.0.1:$PORT" "unix:$rcon_socket" | { grep -E "FAIL|checks passed" || true; }
        else
            echo "run 2, over TLS, RCON over TCP with its secret:"
            HOTEL_TLS_CA=$tls/a.crt HOTEL_RCON_SECRET=$RCON_SECRET \
                python3 scripts/test_poc.py "127.0.0.1:$PORT" "tcp:127.0.0.1:$RCON_PORT" | { grep -E "FAIL|checks passed" || true; }
            # A replaced certificate is served without a restart; plain http on the TLS port is refused.
            cp "$tls/b.key" "$tls/live.key"
            cp "$tls/b.crt" "$tls/live.crt"
            python3 - "$PORT" "$tls/b.crt" <<'PY'
import http.client, ssl, sys, time
port, ca = int(sys.argv[1]), sys.argv[2]
for _ in range(50):
    try:
        c = http.client.HTTPSConnection("127.0.0.1", port, timeout=5, context=ssl.create_default_context(cafile=ca))
        c.request("GET", "/api/health")
        if c.getresponse().status == 200:
            break
    except ssl.SSLError:
        pass
    time.sleep(0.1)
else:
    sys.exit("TLS: the replaced certificate was not served within 5 s")
try:
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
    c.request("GET", "/api/health")
    c.getresponse()
    sys.exit("TLS: plain http was answered on the TLS port")
except (ConnectionError, http.client.HTTPException, OSError):
    pass
print("TLS: the replaced certificate was served without a restart, and plain http was refused")
PY
        fi
        stop_server
    done
    stop_redis
fi

if run tsan; then
    echo "==== ThreadSanitizer: test_poc.py against the Linux server built with -fsanitize=thread"
    TSAN_BUILD=${LINUX_BUILD}-tsan
    build_server "$TSAN_BUILD" -DHOTEL_SANITIZE=thread
    start_redis
    reports=$TSAN_BUILD/reports
    rm -rf "$reports"
    mkdir -p "$reports"
    # Every race is reported, to a file per process, and the run carries on: the test still has to pass under TSan.
    start_server "$TSAN_BUILD/tsan.log" "${REDIS_ENV[@]}" "${RCON_TCP_ENV[@]}" \
        TSAN_OPTIONS="halt_on_error=0 second_deadlock_stack=1 log_path=$reports/tsan"
    HOTEL_RCON_SECRET=$RCON_SECRET python3 scripts/test_poc.py "127.0.0.1:$PORT" "tcp:127.0.0.1:$RCON_PORT" |
        { grep -E "FAIL|checks passed" || true; }
    stop_server
    stop_redis
    if grep -lqs "WARNING: ThreadSanitizer" "$reports"/*; then
        grep -hE "^(WARNING|SUMMARY): ThreadSanitizer" "$reports"/* | sort | uniq -c
        echo "ThreadSanitizer reports, in full: ${reports#/src/}/"
        exit 1
    fi
    echo "no races reported"
fi

if run fuzz; then
    targets=$(ls test/fuzz/*_fuzz.cpp | wc -l)
    each=$((FUZZ_SECONDS / targets > 0 ? FUZZ_SECONDS / targets : 1))
    echo "==== fuzzing, $FUZZ_SECONDS s: $each s for each of $targets targets"
    scripts/fuzz.sh "" "$each"
fi
