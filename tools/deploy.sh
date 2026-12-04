#!/usr/bin/env bash
# Build a sketch with its pinned profile and flash it to a USB-connected Pico 2.
# Usage: tools/deploy.sh <sketch_dir> [--build-only]
# Works whether the Pico is running arduino-pico firmware (a 1200 baud "touch"
# on its serial port reboots it into BOOTSEL) or already sitting in BOOTSEL
# (blank board, or button held).
set -euo pipefail
cd "$(dirname "$0")/.."
sketch=${1:?usage: tools/deploy.sh <sketch_dir> [--build-only]}
name=$(basename "$sketch")
out=build/$name
arduino-cli compile --profile pico2 --output-dir "$out" "$sketch"
[[ ${2:-} == --build-only ]] && exit 0
picotool=$(ls -d "$HOME"/.arduino15/packages/rp2040/tools/pqt-picotool/*/picotool | tail -1)
if ! "$picotool" info >/dev/null 2>&1; then
  port=$(ls /dev/serial/by-id/usb-Raspberry_Pi_* 2>/dev/null | head -1 || true)
  [[ -n $port ]] || { echo "No Pico found: not in BOOTSEL and no serial port" >&2; exit 1; }
  echo "Rebooting $port into BOOTSEL (1200 baud touch)"
  stty -F "$port" 1200 || true
  for _ in $(seq 1 50); do "$picotool" info >/dev/null 2>&1 && break; sleep 0.2; done
fi
"$picotool" load "$out/$name.ino.uf2" -x
