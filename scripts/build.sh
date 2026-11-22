#!/bin/bash
# Builds the app with ESP-IDF in docker and puts the binaries in firmware/. The files are copied into the container because Docker Desktop
# may not be able to mount this folder. firmware/ contains the Wi-Fi and API passwords: do not share it.
# HOTEL_SECRETS_FILE builds with other secrets than main/secrets.h, and FIRMWARE_OUT puts the binaries elsewhere than firmware/:
# scripts/docker_check.sh builds with throwaway ones, into build-docker/firmware, and leaves firmware/ as it was.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SECRETS=${HOTEL_SECRETS_FILE:-$ROOT/main/secrets.h}
OUT=${FIRMWARE_OUT:-$ROOT/firmware}
[ -f "$SECRETS" ] || { echo "$SECRETS is missing: run python3 scripts/setup_secrets.py" >&2; exit 1; }

C=ws-poc-build-$$
trap 'docker rm -f "$C" >/dev/null 2>&1 || true' EXIT
docker create --name "$C" -w /project espressif/idf:v5.5.1 bash -c '
  set -o pipefail  # a failed build fails the container, and this script, before anything is copied into firmware/
  . "$IDF_PATH/export.sh" >/dev/null 2>&1
  idf.py set-target esp32 >/dev/null
  idf.py build 2>&1 | tail -25' >/dev/null
for f in CMakeLists.txt sdkconfig.defaults main components; do docker cp -q "$ROOT/$f" "$C:/project/$f"; done
docker cp -q "$SECRETS" "$C:/project/main/secrets.h"
docker start -a "$C"

mkdir -p "$OUT"
chmod 700 "$OUT"
docker cp -q "$C:/project/build/bootloader/bootloader.bin" "$OUT/"
docker cp -q "$C:/project/build/partition_table/partition-table.bin" "$OUT/"
docker cp -q "$C:/project/build/ws_poc.bin" "$OUT/"
echo "built into ${OUT#"$ROOT"/}/"
