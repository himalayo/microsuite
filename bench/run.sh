#!/bin/bash
# Runs bench against this hotel's Linux server and against Arcturus, at each user count, and compares them:
#   ARCTURUS_DIR=path/to/Arcturus-Community bench/run.sh [N ...]     default 25 50 100 200 250
#   bench/run.sh --only hotel [N ...]                                 this hotel only (no ARCTURUS_DIR needed)
# For every count, each server is started fresh, warmed up with a short run (the JVM compiles as it goes), then measured. Results go
# to build-bench/results/SERVER-N.json; bench/compare.py prints them side by side at the end. Extra flags for bench can be given
# in BENCH_FLAGS, e.g. BENCH_FLAGS="-chat 60s -walk 60s".
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT="$ROOT/build-bench/results"
BIN="$ROOT/build-bench/hotelbench"
HOTEL_PORT=18080
mkdir -p "$OUT"
servers=(hotel arcturus)
if [ "${1:-}" = "--only" ]; then
    servers=("$2")
    shift 2
fi
counts=("$@")
[ ${#counts[@]} -gt 0 ] || counts=(25 50 100 200 250)
(cd "$ROOT/bench" && go build -o "$BIN" .)
export HOTEL_PERSIST=0  # every run starts from an empty hotel, and its bench users are not saved
export BENCH_PASSWORD=bench-password  # the benchN accounts' password: they exist only on this test server, until it stops
export HOTEL_REGISTRATIONS_PER_HOUR=0  # every bench user registers from 127.0.0.1
WARMUP=(-idle 2s -chat 8s -walk 8s)
# shellcheck disable=SC2206
EXTRA=(${BENCH_FLAGS:-})

hotel_pid=""
stop_hotel() {
    [ -n "$hotel_pid" ] && kill "$hotel_pid" 2>/dev/null && wait "$hotel_pid" 2>/dev/null || true
    hotel_pid=""
}
trap 'stop_hotel; "$ROOT/bench/arcturus.sh" stop' EXIT

[[ " ${servers[*]} " == *" arcturus "* ]] && "$ROOT/bench/arcturus.sh" stop
for n in "${counts[@]}"; do
    for server in "${servers[@]}"; do
        echo "#### $server, $n users"
        if [ "$server" = hotel ]; then
            # uWebSockets listens with SO_REUSEPORT: a second server on the port would silently share the connections.
            if (exec 3<>"/dev/tcp/127.0.0.1/$HOTEL_PORT") 2>/dev/null; then
                echo "port $HOTEL_PORT is already in use" >&2
                exit 1
            fi
            "$ROOT/scripts/linux.sh" $HOTEL_PORT </dev/null >"$OUT/hotel-$n.log" 2>&1 &
            hotel_pid=$!
            for _ in $(seq 120); do grep -q READY "$OUT/hotel-$n.log" && break; sleep 0.5; done
            pid=$(pgrep -P "$hotel_pid" -x hotel_server || echo "$hotel_pid")  # linux.sh execs it, so usually the same pid
            target=(-ws "ws://127.0.0.1:$HOTEL_PORT/hotel" -register "http://127.0.0.1:$HOTEL_PORT" -pid "hotel=$pid")
            "$BIN" "${target[@]}" -users "$n" "${WARMUP[@]}" >/dev/null
            "$BIN" "${target[@]}" -users "$n" -label "hotel" -json "$OUT/hotel-$n.json" "${EXTRA[@]}"
            stop_hotel
        else
            pids=$("$ROOT/bench/arcturus.sh" start "$n")
            a=${pids#arcturus=}
            a=${a%% *}
            m=${pids##*mariadb=}
            target=(-ws "ws://127.0.0.1:2096/" -tickets bench-ticket- -pid "arcturus=$a" -pid "mariadb=$m")
            "$BIN" "${target[@]}" -users "$n" "${WARMUP[@]}" >/dev/null
            "$ROOT/bench/arcturus.sh" tickets "$n"
            "$BIN" "${target[@]}" -users "$n" -label "arcturus" -json "$OUT/arcturus-$n.json" "${EXTRA[@]}"
            "$ROOT/bench/arcturus.sh" stop
        fi
    done
done
python3 "$ROOT/bench/compare.py" "$OUT"
