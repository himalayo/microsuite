#!/bin/bash
# Builds and runs the host unit tests in test/host with the system g++ (and OpenSSL's libcrypto, for SHA-256), without ESP-IDF or a
# board. Each test links test/host/fake_platform.cpp, hotel_core's platform for tests. A test whose first line is
# "// host_test: link hotel_core" also links all of hotel_core except the RCON commands, which need cJSON.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
CORE_DIR="$ROOT/components/hotel_core"
CORE_SOURCES=$(ls "$CORE_DIR"/core/*.cpp "$CORE_DIR"/hotel/*.cpp "$CORE_DIR"/hotel/inventory/*.cpp)
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
count=0
for t in "$ROOT"/test/host/*_test.cpp; do
    name=$(basename "$t" .cpp)
    count=$((count + 1))
    extra=""
    if head -1 "$t" | grep -q "^// host_test: link hotel_core"; then extra=$CORE_SOURCES; fi
    # shellcheck disable=SC2086
    g++ -std=gnu++20 -Wall -Wextra -g -fsanitize=address,undefined -fno-sanitize-recover=all \
        -I"$ROOT/test/host" -I"$CORE_DIR" "$t" "$ROOT/test/host/fake_platform.cpp" $extra -lcrypto -o "$OUT/$name"
    echo "== $name"
    "$OUT/$name"
done
echo "== all $count host tests built and passed"  # set -e: a test that fails to build or run stops the script before this line
