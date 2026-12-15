#!/bin/bash
# What the fuzz targets reach: each is built with clang's source coverage (no libFuzzer, test/fuzz/replay_main.cpp instead), run on
# its seeds and on the corpus scripts/fuzz.sh has grown, and the lines run reported per source file of hotel_core, least covered
# first. For finding the modules a target never gets into, before fuzzing longer.
#
#   scripts/fuzz_coverage.sh                every target
#   scripts/fuzz_coverage.sh hotel_fuzz     one
#
# Builds and reports go in FUZZ_COVERAGE_OUT, build-fuzz-coverage by default: REPORT_TARGET.txt per target, and coverage.txt for all
# the targets together. The corpus is read from FUZZ_OUT (build-fuzz).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/scripts/jobs.sh"
CORE_DIR="$ROOT/components/hotel_core"
OUT=${FUZZ_COVERAGE_OUT:-$ROOT/build-fuzz-coverage}
CORPUS=${FUZZ_OUT:-$ROOT/build-fuzz}/corpus
LINUX_BUILD=${LINUX_BUILD:-$ROOT/build-linux}
CJSON_DIR=${CJSON_DIR:-$LINUX_BUILD/_deps/cjson-src}
LLVM_SUFFIX=${LLVM_SUFFIX:-$(clang --version | sed -nE 's/.*clang version ([0-9]+).*/-\1/p')}
PROFDATA=llvm-profdata$LLVM_SUFFIX
COV=llvm-cov$LLVM_SUFFIX
if [ ! -f "$CJSON_DIR/cJSON.c" ]; then
    echo "fetching cJSON: configuring $LINUX_BUILD" >&2
    cmake -S "$ROOT/linux" -B "$LINUX_BUILD" -G Ninja >/dev/null
fi
COVER=(-fprofile-instr-generate -fcoverage-mapping)
export FLAGS_LINE="-std=gnu++20 -g -O0 -D_GLIBCXX_ASSERTIONS ${COVER[*]} -I$ROOT/test/host -I$ROOT/test/fuzz -I$CORE_DIR -I$CJSON_DIR -I$ROOT/components/nanopb -I$ROOT/components/hotel_commands -I$ROOT/components/hotel_staff -DPB_FIELD_32BIT -DPB_ENABLE_MALLOC"
export OBJ="$OUT/obj"
mkdir -p "$OBJ"

object_of() {
    local rel="${1#"$2"/}"
    echo "$OBJ/$(echo "${rel%.*}" | tr / _).o"
}
compile() {
    local obj
    obj=$(object_of "$1" "$2")
    local newer_header
    newer_header=$(find "$2/components/hotel_core" "$2/components/hotel_commands" "$2/components/hotel_staff" "$2/test/host" \( -name '*.hpp' -o -name '*.h' \) -newer "$obj" -print -quit 2>/dev/null)
    if [ ! -f "$obj" ] || [ "$1" -nt "$obj" ] || [ -n "$newer_header" ]; then
        # shellcheck disable=SC2086
        case "$1" in
            *.c) clang -g -O0 -DPB_FIELD_32BIT -DPB_ENABLE_MALLOC -c "$1" -o "$obj" ;;  # cJSON and nanopb: not ours, not measured
            *) clang++ $FLAGS_LINE -c "$1" -o "$obj" ;;
        esac
    fi
}
export -f object_of compile
SOURCES=$({ ls "$CORE_DIR"/core/*.cpp "$ROOT"/components/hotel_commands/*.cpp "$ROOT"/components/hotel_staff/*.cpp; find "$CORE_DIR"/hotel "$CORE_DIR"/api -name "*.cpp"; echo "$ROOT/test/host/fake_platform.cpp"
            echo "$CJSON_DIR/cJSON.c"; ls "$ROOT"/components/nanopb/*.c; } | sort)
echo "$SOURCES" | xargs -P "$(build_jobs)" -I{} bash -c 'compile "$1" "$2"' _ {} "$ROOT"
OBJECTS=$(while read -r src; do object_of "$src" "$ROOT"; done <<< "$SOURCES")
for obj in "$OBJ"/*.o; do
    grep -qxF "$obj" <<< "$OBJECTS" || rm -f "$obj"
done

targets=("${1:-}")
if [ -z "${targets[0]}" ]; then
    targets=()
    for t in "$ROOT"/test/fuzz/*_fuzz.cpp; do targets+=("$(basename "$t" .cpp)"); done
fi
# Only hotel_core's own sources are reported: not the tests' fakes, the targets, or cJSON.
IGNORE='(test/|_deps/|cJSON)'
binaries=()
profiles=()
for name in "${targets[@]}"; do
    objects=$OBJECTS
    if grep -q "^// fuzz: own redis" "$ROOT/test/fuzz/$name.cpp"; then objects=$(echo "$OBJECTS" | grep -v "_core_redis.o"); fi
    # shellcheck disable=SC2086
    clang++ $FLAGS_LINE "$ROOT/test/fuzz/$name.cpp" "$ROOT/test/fuzz/replay_main.cpp" $objects -lcrypto -o "$OUT/$name"
    rm -f "$OUT/$name".*.profraw
    echo "== $name: replaying $(find "$ROOT/test/fuzz/seeds/$name" "$CORPUS/$name" -type f 2>/dev/null | wc -l) inputs"
    LLVM_PROFILE_FILE="$OUT/$name.%p.profraw" "$OUT/$name" "$ROOT/test/fuzz/seeds/$name" "$CORPUS/$name" \
        "$ROOT/test/fuzz/crashes/$name" >/dev/null 2>&1 || echo "   (the replay stopped early: a crash input in the corpus?)"
    "$PROFDATA" merge -sparse "$OUT/$name".*.profraw -o "$OUT/$name.profdata"
    "$COV" report "$OUT/$name" -instr-profile="$OUT/$name.profdata" -ignore-filename-regex="$IGNORE" >"$OUT/REPORT_$name.txt"
    tail -1 "$OUT/REPORT_$name.txt" | awk '{print "   lines: " $(NF-3) " covered of the hotel'"'"'s, regions " $4}'
    binaries+=("$OUT/$name")
    profiles+=("$OUT/$name.profdata")
done
# Every target together: the lines no target reaches, by file, the least covered first (line coverage, then the file).
"$PROFDATA" merge -sparse "${profiles[@]}" -o "$OUT/all.profdata"
objects_args=()
for b in "${binaries[@]:1}"; do objects_args+=(-object "$b"); done
"$COV" report "${binaries[0]}" "${objects_args[@]}" -instr-profile="$OUT/all.profdata" -ignore-filename-regex="$IGNORE" |
    awk -v root="$CORE_DIR/" 'NR > 2 && $1 != "TOTAL" && $1 !~ /^-/ && NF >= 13 {
        file = $1; sub(root, "", file); printf "%7s  %5d/%-5d  %s\n", $(NF-3), $(NF-5) - $(NF-4), $(NF-5), file }' |
    grep -v '^ *- ' | sort -t% -k1,1n >"$OUT/coverage.txt"
echo "== by file, least covered first (line coverage, lines run/lines): ${OUT#"$ROOT"/}/coverage.txt"
head -40 "$OUT/coverage.txt"
