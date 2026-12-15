#!/bin/bash
# Builds the fuzz targets in test/fuzz with clang's libFuzzer, ASan and UBSan, and runs each for a while.
#
#   scripts/fuzz.sh                 every target, 60 s each
#   scripts/fuzz.sh hotel_fuzz 600  one target, 10 minutes
#   FUZZ_JOBS=4 scripts/fuzz.sh     4 fuzzing processes per target
#
# Memory: each fuzzer stops (as an out-of-memory crash) past FUZZ_RSS_MB, 1024 by default, and ASan keeps 32 MB of freed memory
# back instead of 256. FUZZ_JOBS is lowered when the jobs' limits together, for every fuzz.sh running at once, would pass half the
# memory available (or than the container's limit, inside one).
#
# Builds and the corpus go in FUZZ_OUT, build-fuzz by default; cJSON comes from the Linux build, LINUX_BUILD (build-linux).
#
# Each target starts from its seeds (test/fuzz/seeds/TARGET, from test/fuzz/make_seeds.py) and grows a corpus in
# build-fuzz/corpus/TARGET, kept between runs. A crash is written to test/fuzz/crashes/TARGET/; commit it with the fix, and
# scripts/host_test.sh replays it from then on.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/scripts/jobs.sh"
CORE_DIR="$ROOT/components/hotel_core"
OUT=${FUZZ_OUT:-$ROOT/build-fuzz}
SECONDS_EACH=${2:-60}
JOBS=${FUZZ_JOBS:-1}
RSS_MB=${FUZZ_RSS_MB:-1024}
export ASAN_OPTIONS=${ASAN_OPTIONS:-quarantine_size_mb=32}
available_mb=$(awk '/MemAvailable/ {print int($2 / 1024)}' /proc/meminfo)
# In a container, /proc/meminfo is the host's: its cgroup's limit, when there is one, is what counts.
if [ -r /sys/fs/cgroup/memory.max ] && limit=$(cat /sys/fs/cgroup/memory.max) && [ "$limit" != max ]; then
    used=$(cat /sys/fs/cgroup/memory.current 2>/dev/null || echo 0)
    cgroup_mb=$(((limit - used) / 1048576))
    if [ "$cgroup_mb" -lt "$available_mb" ]; then available_mb=$cgroup_mb; fi
fi
# fuzz.sh processes, this one included; less one, as $(...) runs in a copy of this shell, which pgrep counts too.
running=$(($(pgrep -cx fuzz.sh || true) - 1))
max_jobs=$((available_mb / 2 / RSS_MB / (running > 0 ? running : 1)))
if [ "$JOBS" -gt "$max_jobs" ]; then
    echo "FUZZ_JOBS=$JOBS would pass half of the ${available_mb} MB available; running $((max_jobs > 0 ? max_jobs : 1))" >&2
    JOBS=$((max_jobs > 0 ? max_jobs : 1))
fi
LINUX_BUILD=${LINUX_BUILD:-$ROOT/build-linux}
CJSON_DIR=${CJSON_DIR:-$LINUX_BUILD/_deps/cjson-src}
if [ ! -f "$CJSON_DIR/cJSON.c" ]; then
    echo "fetching cJSON: configuring $LINUX_BUILD" >&2
    cmake -S "$ROOT/linux" -B "$LINUX_BUILD" -G Ninja >/dev/null
fi
# fuzzer-no-link: coverage for libFuzzer in every object; the targets link libFuzzer itself. _GLIBCXX_ASSERTIONS: an index past a
# vector's size but within its capacity is no error to ASan (hotel_fuzz walked from a door off the map that way, unseen).
FLAGS=(-std=gnu++20 -g -O1 -D_GLIBCXX_ASSERTIONS -fsanitize=address,undefined,fuzzer-no-link -fno-sanitize-recover=all -I"$ROOT/test/host" -I"$ROOT/test/fuzz"
       -I"$CORE_DIR" -I"$CJSON_DIR" -I"$ROOT/components/nanopb" -I"$ROOT/components/hotel_commands" -I"$ROOT/components/hotel_staff" -DPB_FIELD_32BIT -DPB_ENABLE_MALLOC)
export FLAGS_LINE="${FLAGS[*]}" OBJ="$OUT/obj"

# The object a source compiles to: its path from the repo, / as _.
object_of() {
    local rel="${1#"$2"/}"
    echo "$OBJ/$(echo "${rel%.*}" | tr / _).o"
}
compile() {
    local obj
    obj=$(object_of "$1" "$2")
    # Again when the source or any header is newer than the object.
    local newer_header
    newer_header=$(find "$2/components/hotel_core" "$2/components/hotel_commands" "$2/components/hotel_staff" "$2/test/host" \( -name '*.hpp' -o -name '*.h' \) -newer "$obj" -print -quit 2>/dev/null)
    if [ ! -f "$obj" ] || [ "$1" -nt "$obj" ] || [ -n "$newer_header" ]; then
        # shellcheck disable=SC2086
        case "$1" in
            *.c) clang -g -O1 -fsanitize=address,undefined,fuzzer-no-link -DPB_FIELD_32BIT -DPB_ENABLE_MALLOC -c "$1" -o "$obj" ;;
            *) clang++ $FLAGS_LINE -c "$1" -o "$obj" ;;
        esac
    fi
}
export -f object_of compile
mkdir -p "$OBJ"
SOURCES=$({ ls "$CORE_DIR"/core/*.cpp "$ROOT"/components/hotel_commands/*.cpp "$ROOT"/components/hotel_staff/*.cpp; find "$CORE_DIR"/hotel "$CORE_DIR"/api -name "*.cpp"; echo "$ROOT/test/host/fake_platform.cpp"
            echo "$CJSON_DIR/cJSON.c"; ls "$ROOT"/components/nanopb/*.c; } | sort)
echo "$SOURCES" | xargs -P "$(build_jobs)" -I{} bash -c 'compile "$1" "$2"' _ {} "$ROOT"
# Linked: the objects of today's sources only. One whose source was moved or removed stays in the cache otherwise, and would
# be linked with the one that replaced it; it is removed.
OBJECTS=$(while read -r src; do object_of "$src" "$ROOT"; done <<< "$SOURCES")
for obj in "$OBJ"/*.o; do
    grep -qxF "$obj" <<< "$OBJECTS" || rm -f "$obj"
done

targets=("${1:-}")
if [ -z "${targets[0]}" ]; then
    targets=()
    for t in "$ROOT"/test/fuzz/*_fuzz.cpp; do targets+=("$(basename "$t" .cpp)"); done
fi
failed=0
for name in "${targets[@]}"; do
    # A target with the line "// fuzz: own redis" defines core::redis::query itself, and is linked without core/redis.cpp.
    objects=$OBJECTS
    if grep -q "^// fuzz: own redis" "$ROOT/test/fuzz/$name.cpp"; then objects=$(echo "$OBJECTS" | grep -v "_core_redis.o"); fi
    # shellcheck disable=SC2086
    clang++ "${FLAGS[@]}" -fsanitize=fuzzer "$ROOT/test/fuzz/$name.cpp" $objects -lcrypto -o "$OUT/$name"
    mkdir -p "$OUT/corpus/$name" "$ROOT/test/fuzz/crashes/$name"
    echo "== $name, ${SECONDS_EACH} s (log: ${OUT#"$ROOT"/}/$name.log)"
    # The new corpus entries go to the first directory; the seeds are read, not written. With -jobs, each job also logs to
    # fuzz-N.log in the target's own directory, so targets can run at the same time.
    RUN="$OUT/run/$name"
    mkdir -p "$RUN"
    rm -f "$RUN"/fuzz-*.log
    # A target's dictionary (test/fuzz/dicts/TARGET.dict, from make_seeds.py), when it has one: tokens its inputs are made of.
    dict=()
    if [ -f "$ROOT/test/fuzz/dicts/$name.dict" ]; then dict=(-dict="$ROOT/test/fuzz/dicts/$name.dict"); fi
    if (cd "$RUN" && "$OUT/$name" -max_total_time="$SECONDS_EACH" -jobs="$JOBS" -workers="$JOBS" -timeout=10 -rss_limit_mb="$RSS_MB" \
        -malloc_limit_mb="$RSS_MB" "${dict[@]}" \
        -artifact_prefix="$ROOT/test/fuzz/crashes/$name/" -print_final_stats=1 \
        "$OUT/corpus/$name" "$ROOT/test/fuzz/seeds/$name" >"$OUT/$name.log" 2>&1); then
        grep -E "DONE|stat::number_of_executed_units" "$OUT/$name.log" | tail -2
    else
        failed=1
        logs=("$OUT/$name.log")
        if [ "$JOBS" -gt 1 ]; then logs=("$RUN"/fuzz-*.log); fi
        grep -hE -A30 "ERROR: (AddressSanitizer|libFuzzer|LeakSanitizer)|runtime error" "${logs[@]}" 2>/dev/null |
            grep -vE "in fuzzer::|libc_start|^0x|^\s*$|^Base64|^stat::" | head -40
        echo "== $name FAILED; the input is in test/fuzz/crashes/$name/"
    fi
done
exit $failed
