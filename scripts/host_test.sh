#!/bin/bash
# Builds and runs the host unit tests in test/host with the system g++ (and OpenSSL's libcrypto, for SHA-256), without ESP-IDF or a
# board. Each test links test/host/fake_platform.cpp, hotel_core's platform for tests. A test whose first line is
# "// host_test: link hotel_core" also links all of hotel_core except the RCON commands; "// host_test: link hotel_core, own redis"
# all of it but core/redis.cpp too, for a test that answers Redis itself. hotel_core is compiled once, in parallel,
# and linked into each of those tests; every test is a program of its own, so each starts with a fresh hotel. cJSON, which
# hotel/persist needs, is the copy the Linux build (LINUX_BUILD, default build-linux) fetches, or CJSON_DIR: configuring that build
# fetches it, if it has not yet.
# Then the fuzz targets in test/fuzz are built without libFuzzer (test/fuzz/replay_main.cpp) and run on their seeds and on every
# crash scripts/fuzz.sh has saved, so what was once found and fixed stays fixed.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/scripts/jobs.sh"
CORE_DIR="$ROOT/components/hotel_core"

# The hotel's clients outside hotel_core (the chat commands, the members' and the staff's) include nothing of it but its typed API:
# hotel/api/client.hpp (typed.hpp, api.hpp, local.hpp) and the modules' .api.hpp; not nanopb's .pb.h, nor anything else. And the
# API's generated code is what its .proto files say.
for f in "$ROOT"/components/hotel_commands/*.[ch]pp "$ROOT"/components/hotel_staff/*.[ch]pp; do
    if grep -nE '^#include "hotel/' "$f" | grep -vE '"hotel/api/(client|typed|api|local)\.hpp"|"hotel/[a-z_]+/[a-z_]+\.api\.hpp"'; then
        echo "${f#"$ROOT"/} includes hotel_core past its typed API (hotel/api/client.hpp, hotel/<module>/<module>.api.hpp)" >&2
        exit 1
    fi
done
"$ROOT/scripts/gen_protos.sh" --check
# Inside hotel_core, no include points up a layer: infrastructure, domain (users, rooms, items, inventory), features, composition.
python3 "$ROOT/scripts/check_layers.py"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
LINUX_BUILD=${LINUX_BUILD:-$ROOT/build-linux}
CJSON_DIR=${CJSON_DIR:-$LINUX_BUILD/_deps/cjson-src}
if [ ! -f "$CJSON_DIR/cJSON.c" ]; then
    echo "fetching cJSON: configuring $LINUX_BUILD" >&2
    cmake -S "$ROOT/linux" -B "$LINUX_BUILD" -G Ninja >/dev/null
fi
# float-cast-overflow is in clang's undefined, not in GCC's.
FLAGS=(-std=gnu++20 -Wall -Wextra -g -D_GLIBCXX_ASSERTIONS -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -I"$ROOT/test/host"
       -I"$CORE_DIR" -I"$CJSON_DIR" -I"$ROOT/components/nanopb" -I"$ROOT/components/hotel_commands" -I"$ROOT/components/hotel_staff" -DPB_FIELD_32BIT -DPB_ENABLE_MALLOC)
export OUT
export FLAGS_LINE="${FLAGS[*]}"

# One object per source, named after its path so hotel/club.cpp and hotel/inventory/club.cpp cannot clash.
compile() {
    local rel="${1#"$2"/}"
    local obj="$OUT/obj/$(echo "${rel%.cpp}" | tr / _).o"
    # shellcheck disable=SC2086
    g++ $FLAGS_LINE -c "$1" -o "$obj"
}
export -f compile
mkdir -p "$OUT/obj"
{ ls "$CORE_DIR"/core/*.cpp "$CORE_DIR"/api/*.cpp "$ROOT"/components/hotel_commands/*.cpp "$ROOT"/components/hotel_staff/*.cpp; find "$CORE_DIR"/hotel -name "*.cpp"
  echo "$ROOT/test/host/fake_platform.cpp"
  echo "$ROOT/test/fuzz/replay_main.cpp"; } |
    xargs -P "$(build_jobs)" -I{} bash -c 'compile "$1" "$2"' _ {} "$ROOT"
# The packet arena goes with the platform, which every test links: the platform is handed packets, and releases them.
PLATFORM_OBJECTS="$OUT/obj/test_host_fake_platform.o $OUT/obj/components_hotel_core_core_packets.o"
gcc -std=c99 -g -fsanitize=address,undefined -c "$CJSON_DIR/cJSON.c" -o "$OUT/obj/cjson.o"
# nanopb's runtime, named as a component's objects so it is linked with hotel_core's.
for src in "$ROOT"/components/nanopb/*.c; do
    gcc -std=c99 -g -fsanitize=address,undefined -DPB_FIELD_32BIT -DPB_ENABLE_MALLOC -c "$src" -o "$OUT/obj/components_nanopb_$(basename "$src" .c).o"
done
CORE_OBJECTS="$(ls "$OUT"/obj/components_*.o | grep -vE "core_packets.o|hotel_core_api_" | tr '\n' ' ') $OUT/obj/cjson.o"
API_OBJECTS=$(ls "$OUT"/obj/components_hotel_core_api_*.o | tr '\n' ' ')

count=0
for t in "$ROOT"/test/host/*_test.cpp; do
    name=$(basename "$t" .cpp)
    count=$((count + 1))
    extra=""
    if head -1 "$t" | grep -q "^// host_test: link hotel_core"; then extra=$CORE_OBJECTS; fi
    # "and api" after it: the REST API too (api/), which the other tests leave out.
    if head -1 "$t" | grep -q "^// host_test: link hotel_core and api"; then extra="$CORE_OBJECTS $API_OBJECTS"; fi
    # ", own redis" after it: the test defines core::redis::query itself, and is linked without core/redis.cpp.
    if head -1 "$t" | grep -q "^// host_test: link hotel_core, own redis"; then
        extra=${CORE_OBJECTS//"$OUT/obj/components_hotel_core_core_redis.o"/}
    fi
    # shellcheck disable=SC2086
    g++ "${FLAGS[@]}" "$t" $PLATFORM_OBJECTS $extra -lcrypto -o "$OUT/$name"
    echo "== $name"
    "$OUT/$name"
    rm -f "$OUT/$name"  # each is about 300 MB with the sanitizers, and $OUT may be a tmpfs: only one at a time
done
fuzz=0
for t in "$ROOT"/test/fuzz/*_fuzz.cpp; do
    name=$(basename "$t" .cpp)
    fuzz=$((fuzz + 1))
    # As scripts/fuzz.sh: "// fuzz: own redis" is linked without core/redis.cpp.
    core=$CORE_OBJECTS
    if grep -q "^// fuzz: own redis" "$t"; then core=${CORE_OBJECTS//"$OUT/obj/components_hotel_core_core_redis.o"/}; fi
    # shellcheck disable=SC2086
    g++ "${FLAGS[@]}" -I"$ROOT/test/fuzz" "$t" "$OUT/obj/test_fuzz_replay_main.o" $PLATFORM_OBJECTS $core $API_OBJECTS -lcrypto \
        -o "$OUT/$name"
    echo "== $name"
    "$OUT/$name" "$ROOT/test/fuzz/seeds/$name" "$ROOT/test/fuzz/crashes/$name"
    rm -f "$OUT/$name"
done
echo "== all $count host tests built and passed, and $fuzz fuzz targets replayed"  # set -e: a failure stops the script before this
