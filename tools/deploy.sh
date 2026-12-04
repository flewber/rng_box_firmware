#!/usr/bin/env bash
# Build a sketch with its pinned profile and flash it to a USB-connected Pico 2.
# Usage: tools/deploy.sh <sketch_dir> [--build-only]
# Works whether the Pico is running firmware (picotool -f reboots it into
# BOOTSEL over USB) or already sitting in BOOTSEL (blank board, or button held).
set -euo pipefail
cd "$(dirname "$0")/.."
sketch=${1:?usage: tools/deploy.sh <sketch_dir> [--build-only]}
name=$(basename "$sketch")
out=build/$name
arduino-cli compile --profile pico2 --output-dir "$out" "$sketch"
[[ ${2:-} == --build-only ]] && exit 0
picotool=$(ls -d "$HOME"/.arduino15/packages/rp2040/tools/pqt-picotool/*/picotool | tail -1)
"$picotool" load "$out/$name.ino.uf2" -f -x
