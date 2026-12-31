# RNG box firmware

Firmware for the RNG box: a battery-powered, radio-free Raspberry Pi Pico 2 with a
Waveshare 4.2in V2 e-paper display. Modes: random generators (coin, dice, cards, 1 in N)
seeded from the RP2350 hardware TRNG, a clock with a Y2038 countdown, and Conway's Game of Life.

There is no Wi-Fi or Bluetooth hardware on the device.

## Build and flash (from Linux, no IDE)
Toolchain versions are pinned per sketch in `sketch.yaml` (arduino-pico 6.4.0, GxEPD2 1.6.9).

1. Install arduino-cli (1.6.0 used) and add the core index:
   `arduino-cli config add board_manager.additional_urls https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json`
2. One time: `sudo install -m644 tools/60-rp2-picotool.rules /etc/udev/rules.d/` so picotool can reach the board.
3. `tools/deploy.sh <sketch_dir>` builds and flashes over USB. The first flash of a blank Pico 2 needs BOOTSEL; after that it reboots itself.
   On a box with the power latch, someone must hold the Back button for the whole flash (it keeps the latch on while the Pico is in BOOTSEL; JP1 is never fitted). Agents: ask Alec to hold Back and wait for his go-ahead before every flash. As soon as `tools/deploy.sh` prints "The device was rebooted to start the application", tell Alec he can let go of Back, before any checks or screenshots (Alec, 2026-12-24).

## Contents
| Folder | Purpose |
|---|---|
| `rng_box/` | Main firmware (T007 skeleton): boot and power latch, wake source, screen state machine, refresh scheduler, auto-standby, settings in flash. Mode bodies are stubs (T008, T009, T010) |
| `hello_display/` | First light: full refresh, then 10 partial refreshes of TRNG numbers with timing over serial |
| `display_diag/` | Bench tool: BUSY and reset probes, then GxEPD2 full and partial refresh with driver diagnostics |
| `display_raw/` | Bench tool: raw SSD1683 commands, times BUSY for each update mode (found the 0xF7 hang) |
| `cold_partial/` | T002: partial refresh after the controller lost its RAM (60 wiped cycles, controls, then real USB power cuts) |
| `rtc_check/` | T003: DS3231 scan, set UTC over serial, per-minute Alarm 2 with BBSQW, flag and SQW monitor |
| `border_test/` | T016: cycles border waveform settings (0x3C) over partial refreshes to find one without a grey border |
| `life_demo/` | Bench demo: continuous Game of Life (100x75, TRNG seed, reseeds on death or repeat). Not the T009 mode |
| `trng/` | Direct RP2350 TRNG driver with health checks (D018, T020). Used as a local library: add `- dir: ../trng` to a sketch's `sketch.yaml` |
| `trng_bench/` | T020 bench tool: TRNG throughput, raw capture over serial, error and fault path tests |
| `tools/` | deploy script, udev rule, bitmap converter, `trng_check.py` (bias and runs check on a TRNG capture), `screenshot.py` (panel frame to PNG over serial), `battery_log.py` (fetch and plot the battery test log, T026), `life_reveal/` (host searches behind the Life demos, T025) |
| `pin_scan/` | Carrier bring-up: GPIO shorts to GND, 3V3 or each other, RTC on I2C1 (no bench_clear: it drives the display pins) |
| `input_check/` | Carrier bring-up: raw encoder and button states, quadrature step count |
| `latch_cycle/` | Latch bring-up (T038): HOLD on for 10 s, release, Back wakes it, loop. LED blinks if the box is still on 5 s after the release |
| `panel_off_test/` | Why the panel greys after switch-off (Q56): the T016 border settings again on the carrier pins, first with power kept on, then with the latch really cutting it. Stick click = next, Back = repeat, Action = start again |
| `panel_cycle_test/` | Grey that builds up (Q56): 20 automatic cycles of partial refresh and real shutdown, display lines low vs floating, with refresh-only and shutdown-only controls and a clean white patch to compare with |
| `power_check/` | Carrier bring-up: VBUS, VSYS and GP28 once a second, logged in RAM (`d` dumps it after a USB unplug) |
| `bench_clear/` | Library for every carrier test sketch: hold Generate 5 s to clear the screen to white and sleep the panel |
| `splash_demo/` | Startup splash with Alec's emblem and credit line (D017); bitmap made by `tools/bitmap_to_header.py` from `assets/` |

## Test sketch convention
Every test sketch on the carrier pins includes `bench_clear` (add `- dir: ../bench_clear` plus the three GxEPD2 libraries to `sketch.yaml`, and `#include <bench_clear.h>`), so holding Generate for 5 s always leaves the panel white and asleep for storage. It runs on core 1, so such a sketch cannot use core 1 itself. Exceptions: `pin_scan`, and sketches still on the old breadboard pins (add it when porting them).

Copyright (c) 2026 Alec Steinkraus.
