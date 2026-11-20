#!/bin/bash
# Builds and runs the host unit tests in test/host with the system g++, without ESP-IDF or a board. ESP-IDF headers the tested code
# needs are replaced by the stand-ins in test/host/stubs.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
for t in "$ROOT"/test/host/*_test.cpp; do
    name=$(basename "$t" .cpp)
    g++ -std=gnu++20 -Wall -Wextra -g -fsanitize=address,undefined -fno-sanitize-recover=all \
        -I"$ROOT/test/host/stubs" -I"$ROOT/main" "$t" -o "$OUT/$name"
    echo "== $name"
    "$OUT/$name"
done
