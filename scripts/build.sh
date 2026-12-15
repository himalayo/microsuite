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
# Compiler processes at once: each hotel file takes 350-500 MB to compile, so as many as the free memory fits at 700 MB each (at
# most one per CPU, at least one). HOTEL_BUILD_JOBS overrides it. Ninja's own default, CPUs + 2, can run the machine out of memory.
if [ -z "${HOTEL_BUILD_JOBS:-}" ]; then
  avail_mb=$(awk '/^MemAvailable:/ {print int($2 / 1024)}' /proc/meminfo 2>/dev/null || echo 0)
  HOTEL_BUILD_JOBS=$(( avail_mb / 700 ))
  cpus=$(nproc 2>/dev/null || echo 2)
  [ "$HOTEL_BUILD_JOBS" -gt "$cpus" ] && HOTEL_BUILD_JOBS=$cpus
  [ "$HOTEL_BUILD_JOBS" -lt 1 ] && HOTEL_BUILD_JOBS=1
fi

C=ws-poc-build-$$
trap 'docker rm -f "$C" >/dev/null 2>&1 || true' EXIT
# ninja is run itself, after idf.py has configured the project, so the number of jobs can be set. Only failures are shown in full.
docker create --name "$C" -w /project -e JOBS="$HOTEL_BUILD_JOBS" espressif/idf:v5.5.1 bash -c '
  set -o pipefail  # a failed build fails the container, and this script, before anything is copied into firmware/
  . "$IDF_PATH/export.sh" >/dev/null 2>&1
  idf.py set-target esp32 >/dev/null
  idf.py reconfigure >/dev/null
  echo "building with $JOBS jobs"
  if ! ninja -C build -j "$JOBS" > /tmp/build.log 2>&1; then
    grep -A25 "^FAILED\|error:\|Killed" /tmp/build.log | head -80
    tail -3 /tmp/build.log
    exit 1
  fi
  grep -E "binary size|warning:" /tmp/build.log | tail -25' >/dev/null
for f in CMakeLists.txt sdkconfig.defaults partitions.csv main components; do docker cp -q "$ROOT/$f" "$C:/project/$f"; done
docker cp -q "$SECRETS" "$C:/project/main/secrets.h"
docker start -a "$C"

mkdir -p "$OUT"
chmod 700 "$OUT"
docker cp -q "$C:/project/build/bootloader/bootloader.bin" "$OUT/"
docker cp -q "$C:/project/build/partition_table/partition-table.bin" "$OUT/"
docker cp -q "$C:/project/build/ws_poc.bin" "$OUT/"
docker cp -q "$C:/project/build/ws_poc.elf" "$OUT/"  # to decode a backtrace (monitor.py, xtensa addr2line)
echo "built into ${OUT#"$ROOT"/}/"
