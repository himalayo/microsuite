#!/bin/bash
# Builds the app with ESP-IDF in docker and puts the binaries in firmware/. The files are copied into the container because Docker Desktop
# may not be able to mount this folder. firmware/ contains the Wi-Fi and API passwords: do not share it.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
[ -f "$ROOT/main/secrets.h" ] || { echo "main/secrets.h is missing: run python3 scripts/setup_secrets.py" >&2; exit 1; }

C=ws-poc-build-$$
trap 'docker rm -f "$C" >/dev/null 2>&1 || true' EXIT
docker create --name "$C" -w /project espressif/idf:v5.5.1 bash -c '
  set -o pipefail  # a failed build fails the container, and this script, before anything is copied into firmware/
  . "$IDF_PATH/export.sh" >/dev/null 2>&1
  idf.py set-target esp32 >/dev/null
  idf.py build 2>&1 | tail -25' >/dev/null
for f in CMakeLists.txt sdkconfig.defaults main components; do docker cp -q "$ROOT/$f" "$C:/project/$f"; done
docker start -a "$C"

mkdir -p "$ROOT/firmware"
chmod 700 "$ROOT/firmware"
docker cp -q "$C:/project/build/bootloader/bootloader.bin" "$ROOT/firmware/"
docker cp -q "$C:/project/build/partition_table/partition-table.bin" "$ROOT/firmware/"
docker cp -q "$C:/project/build/ws_poc.bin" "$ROOT/firmware/"
echo "built into firmware/"
