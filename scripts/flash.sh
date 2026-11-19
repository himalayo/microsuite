#!/bin/bash
# Erases the ESP32 and flashes firmware/.   scripts/flash.sh [/dev/ttyUSB0]      needs esptool (pip install esptool)
set -euo pipefail
F=$(cd "$(dirname "$0")/../firmware" && pwd)
PORT=${1:-/dev/ttyUSB0}
ESPTOOL=${ESPTOOL:-$(command -v esptool || command -v esptool.py)}
"$ESPTOOL" --chip esp32 --port "$PORT" -b 460800 write-flash --erase-all --flash-mode dio --flash-freq 40m --flash-size 4MB \
  0x1000 "$F/bootloader.bin" 0x8000 "$F/partition-table.bin" 0x10000 "$F/ws_poc.bin"
